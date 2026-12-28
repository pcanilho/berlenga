// Indirect light reuse across pixels and frames: ReSTIR GI (Ouyang et al. 2021), with
// generalized RIS weights (Lin et al. 2022). See docs/ideas/indirect-reuse.md.
//
// Where a pixel's camera ray first hits a surface and takes the diffuse lobe, the first bounce
// is kept as a sample: the point it reached (x2), that point's normal and the radiance that
// came back. Raygen resamples the pixel's samples' first bounces with last frame's reservoir
// for the same surface and two neighbours', reconnecting this surface to their x2, and shades
// the diffuse lobe of every sample that took it with the sample chosen. Weights are taken in
// area measure at x2, where the reconnection shift needs no Jacobian, with the balance heuristic
// over the surfaces' targets. A sample that reached nothing (the sky) is a direction, in solid
// angle.
//
// Since step 2 of docs/ideas/restir-pt.md the resampling runs in passes of its own after the trace
// (rt_launch_band.pass): the trace writes each pixel's initial reservoir, a temporal pass resamples
// it with last frame's, and a spatial pass with this frame's neighbours' temporal reservoirs, then
// shades. Moving it out of the trace keeps the reuse's state off the path loop's registers, and lets
// spatial reuse see this frame's samples rather than last frame's.
//
// Binding 52: header (flags, last frame's light count, width, height), two frames of reservoirs of RT_IR_STRIDE
// uints and the temporal pass's, this frame's surface records of RT_IR_RECORD uints, the paired shifts'
// transmittances (RT_IR_PAIR_VIS uints a pixel; with neighbour selection RT_IR_PAIR_VIS_SELECT, every table's and
// the tables chosen), the pairing tables (render_raytracing.cpp, _rt_ir_pairing_tables()), then the light remap (last
// frame's light index -> this frame's + 1, 0: gone).
//   Reservoir: x1 (relative to the anchor), x1's normal, direction to x2, distance to x2
//   (0: sky), x2's normal, radiance (RGB9E5, rt_ir_pack_rgb()), W, M with the flags and stagnancy (one word), for a
//   hybrid sample (step 3b-2: dir and dist then reach x3, x2's normal is x3's and the radiance comes from x3) its
//   contribution at its surface (RGB9E5), otherwise its target at its own surface (float, -1: not known), the random
//   number state of x1's lobe pick (step 3) and the path's seed.
//   Record (closest hit -> raygen), 43 uints (30-42 raygen's own, rt_ir_keep_x1()): 0-1 the diffuse lobe's weight before its cosine and Burley factor (half
//   rgb) and roughness, 2 shading normal, 3 geometric normal, 4-5 where the surface was last frame (half offset) and
//   its dielectric F0; 6 the roughness of the current sample's x2 (enhanced only, written by the first bounce's hit);
//   (raygen) 7 the direction to the eye, 8 the distance to it, 9 the share of samples shaded from the reservoir (-1: no
//   surface to reuse on); (closest hit, raytracing_restir_pt_inc.glsl) 10-13 the rest of the surface's material for
//   its BSDF (rt_ir_surface(): base colour and metalness, energy compensation, the diffuse and specular modes in 13's
//   high half; no coat, rt_pt_x1_eligible()), 14 the density of the current sample's bounce direction; (closest hit,
//   slice 4b) 15-17 the current sample's positional light sample (deferred bit 31 | light + 1, its random numbers u,
//   selection density), 18-20 what it added (float rgb, taken back out exactly), 21-22 the sample's transmittance
//   (half rgb, b in 22's low half), 23 the surface's lights word (deferred bit 31 | layers << 8 | receiver shadow
//   mask), 24 and 22's high half the offset from x1 to the surface's shadow ray origin (half xyz); 25 the current
//   sample's random number state before its lobe pick (rt_pt_lobe_begin()); (closest hit at x2, rt_pt_x2_eval(), step
//   3b-2) 26 the density of the bounce from x2 and 27-29 x2's BSDF times the cosine for it (float rgb).

#define RT_IR_BINDING 52
layout(set = 0, binding = RT_IR_BINDING, std430) restrict buffer IndirectReuseBuffer {
	uint data[];
}
rt_ir;

#define RT_IR_HEADER 12u // must match RT_INDIRECT_REUSE_HEADER (render_raytracing.h); words 4-9: the variable rate's counters
#define RT_IR_STRIDE 13u // must match RT_INDIRECT_REUSE_STRIDE
#define RT_IR_RECORD 43u // must match RT_INDIRECT_REUSE_RECORD
#define RT_IR_SLOTS 3u // must match RT_INDIRECT_REUSE_SLOTS: two frames of reservoirs, then the temporal pass's
#define RT_IR_TEMPORAL_SLOT 2u
#define RT_IR_PAIR_VIS 6u // must match RT_INDIRECT_REUSE_PAIR_VIS
#define RT_IR_PAIR_SIZE 254 // must match RT_INDIRECT_REUSE_PAIR_SIZE
#define RT_IR_PAIR_VIS_SELECT 17u // must match RT_INDIRECT_REUSE_PAIR_VIS_SELECT
#define RT_IR_PAIR_UINTS 4u // must match RT_INDIRECT_REUSE_PAIR_UINTS
#define RT_IR_PAIR_TABLES 8u // must match RT_INDIRECT_REUSE_PAIR_TABLES
#define RT_IR_REMAP 4096u // must match RT_LIGHTS_MAX: last frame's light index -> this frame's + 1, after the pairing tables
// Memory layout of the per-pixel words (9 Dec): the code addresses them as if each pixel's reservoir (RT_IR_STRIDE
// words, per slot) and record (RT_IR_RECORD words) were contiguous (rt_ir_base(), rt_ir_record_base() give virtual
// addresses, RT_IR_VRES / RT_IR_VREC), and rt_ir_phys() stores them word-major instead:
// word k of every pixel side by side (all slots' pixels for a reservoir word, then each record word), so a warp's
// store or load of one word touches consecutive addresses rather than one memory sector a lane 52 or 172 bytes apart.
// RTXDI keeps its reservoirs in screen-sized arrays for the same reason (Integration.md, block-linear layout). Words
// before the reservoirs (header) and after the records (pair visibility, tables, remap) map to themselves.
#define RT_IR_VRES 0x40000000u // reservoirs: bit 30 | (slot * pixels + pixel) << 4 | word
#define RT_IR_VREC 0x80000000u // records: bit 31 | pixel << 6 | word
uint rt_ir_phys(uint p_v) {
	// Virtual addresses built with bit tags and power-of-two strides (rt_ir_base(), rt_ir_record_base()): the compiler
	// knows the tag bits and that a constant word offset fits in the low bits, so the tests and shifts fold away and a
	// store costs one multiply-add by the plane's size. Physical words stay below bit 30 (about 10 M pixels). Planes are
	// the reuse grid's size (rt_reuse_grid(), the allocation's), so last frame's stay put when the render size changes.
	uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
	if ((p_v & RT_IR_VREC) != 0u) {
		uint r = p_v ^ RT_IR_VREC;
		return RT_IR_HEADER + RT_IR_SLOTS * pixels * RT_IR_STRIDE + (r & 63u) * pixels + (r >> 6u);
	}
	if ((p_v & RT_IR_VRES) != 0u) {
		uint r = p_v ^ RT_IR_VRES;
		return RT_IR_HEADER + (r & 15u) * (RT_IR_SLOTS * pixels) + (r >> 4u);
	}
	return p_v;
}

#define RT_IR_M_CAP 20u // frames of history
#define RT_IR_FALLBACK_M 1u // confidence of a temporal fallback's history (another surface's): as the fresh sample's (GRIS
// allows any confidence; at 4 the frame lost 0.13 dB on lavapipe, at RT_IR_M_CAP 0.65 dB, docs/ideas/restir-pt.md)
#define RT_IR_NEIGHBOURS 3u
// Partners are drawn from pairing tables matched to a uniform disk of 16 px radius (render_raytracing.cpp).
#define RT_IR_NORMAL 0.9 // cosine a neighbour's normal must reach
#define RT_IR_NO_SURFACE 1e30 // x1 of the empty reservoir a pixel without a surface stores (rt_ir_write_initial())
#define RT_IR_PLANE 0.05 // distance off this surface's plane, over the distance to the camera
#define RT_IR_MIN_ROUGHNESS 0.4 // an x2 shinier than this is reused only by its own surface
// Footprint test constant (ReSTIR PT Enhanced, Lin, Kettunen and Wyman, I3D 2026, eq. 5: c / 100 with c = 0.02).
#define RT_IR_FOOTPRINT_C 0.0002

// Hit outputs on the main path (bits 22-23 are free outside peel rays).
#define RT_IR_SURFACE_FLAG (1u << 22) // bounce 0: the surface record was written
#define RT_IR_DIFFUSE_FLAG (1u << 23) // bounce 0: the diffuse lobe was taken; bounce 1: x2 is rough; bounce 2: x3 is rough
// Bit 22 also: bounce 1, x2 may start a hybrid shift (rt_pt_x2_eval()).

// Reservoir flags word: M (bits 0-7), age (8-14), rough (15), hybrid (16), stagnancy as 15-bit unorm (17-31; all ones:
// none yet).
#define RT_IR_ROUGH_BIT (1u << 15)
#define RT_IR_HYBRID_BIT (1u << 16)
#define RT_IR_AGE_SHIFT 8u // frames the sample has been kept
#define RT_IR_AGE_MAX 127u
#define RT_IR_STAGNANCY_SHIFT 17u
#define RT_IR_STAGNANCY_NONE 0x7FFFu
// Final-shading decorrelation for DLSS Ray Reconstruction (RTXDI 3.1's stagnancy mode, ChangeLog 3.1.0, with its
// default parameters): RR expects samples independent from frame to frame, and a reservoir that keeps the same
// sample for many frames feeds it a frozen pattern. Stagnancy is the age of the sample a pixel shades with over
// RT_IR_STAGNANCY_AGE frames, smoothed over time (exponential moving average, RT_IR_STAGNANCY_EMA, reprojected);
// with probability saturate(4 RT_IR_DECORRELATION sqrt(stagnancy)) the pixel shades with its own initial sample
// instead of the resampled one. Both are unbiased estimates, so the mixture is too; the stored reservoir (the
// history) is unchanged.
#define RT_IR_STAGNANCY_AGE 40.0
#define RT_IR_STAGNANCY_EMA 0.2
#define RT_IR_DECORRELATION 0.4

// rendering/pathtracing/indirect_reuse_neighbor_selection (state bit 4): partners chosen by compatibility from all
// RT_IR_PAIR_TABLES tables (rt_ir_select()), each pixel holding every table's transmittance and the tables it chose.
bool rt_ir_selecting() {
	return ((uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u) & 16u) != 0u;
}

// rendering/pathtracing/indirect_reuse_temporal_fallback (state bit 6): where no history is found, last frame's
// reservoir at this pixel (rt_ir_temporal_pass()).
bool rt_ir_temporal_fallback() {
	return ((uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u) & 64u) != 0u;
}

// rendering/pathtracing/indirect_reuse_temporal_visibility_shortcut (state bit 7): the temporal pass traces no ray for
// history of the same surface (rt_ir_temporal_pass()).
bool rt_ir_temporal_visibility_shortcut() {
	return ((uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u) & 128u) != 0u;
}

// rendering/pathtracing/indirect_reuse_variable_rate (state bit 8): variable rate ray tracing (rt_ir_rate()).
bool rt_ir_variable_rate() {
	return ((uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u) & 256u) != 0u;
}

// rendering/pathtracing/indirect_reuse_adaptive_neighbors (state bit 15): settled pixels resample with one partner
// (rt_ir_kept_tables()).
bool rt_ir_adaptive_neighbours() {
	return ((uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u) & 32768u) != 0u;
}

uint rt_ir_pair_vis_uints() {
	return rt_ir_selecting() ? RT_IR_PAIR_VIS_SELECT : RT_IR_PAIR_VIS;
}

bool rt_ir_enabled() {
	// Specialization constant first: with the setting off the whole reuse folds away (no live state across traces).
	if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) == 0u || get_rt_param(RT_PARAM_INDIRECT_REUSE) < 0.5) {
		return false;
	}
	const uvec2 grid = rt_reuse_grid();
	uint pixels = grid.x * grid.y;
	return rt_ir.data[rt_ir_phys(2)] == grid.x && rt_ir.data[rt_ir_phys(3)] == grid.y && all(lessThanEqual(RT_LAUNCH_SIZE.xy, grid)) &&
			uint(rt_ir.data.length()) >= RT_IR_HEADER + pixels * (RT_IR_SLOTS * RT_IR_STRIDE + RT_IR_RECORD + rt_ir_pair_vis_uints()) +
					uint(RT_IR_PAIR_SIZE * RT_IR_PAIR_SIZE) * RT_IR_PAIR_UINTS + RT_IR_REMAP;
}

uint rt_ir_state() {
	return uint(get_rt_param(RT_PARAM_INDIRECT_REUSE)) - 1u; // bit 0: slot written, bit 1: last frame's valid, bit 2: enhanced, bit 3: guiding, bit 4: neighbour selection, bit 5: no duplication cap, bit 6: temporal fallback, bit 7: temporal visibility shortcut, bit 8: variable rate, bits 9-14: its budget in 16ths, bit 15: adaptive neighbour count
}

// rendering/pathtracing/indirect_reuse_enhanced: the ReSTIR PT Enhanced pieces (Lin, Kettunen and Wyman, I3D 2026).
bool rt_ir_enhanced() {
	// The setting also keys the pipeline variant (RT_FLAG_IR_ENHANCED): off, everything behind this folds away.
	return (RT_FLAGS & (RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_ENHANCED)) == (RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_ENHANCED) && (rt_ir_state() & 4u) != 0u;
}

uint rt_ir_record_base(ivec2 p_pixel) {
	return RT_IR_VREC | ((rt_reuse_index(p_pixel) & 0x1FFFFFFu) << 6u); // rt_ir_phys()
}

uint rt_ir_pack_dir(vec3 v) {
	return packUnorm2x16(vec3_to_oct(normalize(v))); // vec3_to_oct() gives 0..1
}

vec3 rt_ir_unpack_dir(uint p) {
	return oct_to_vec3(unpackUnorm2x16(p) * 2.0 - 1.0);
}

// The cosine the path tracer's diffuse sampling weighs a direction by (pi times its density):
// cosine-weighted about the shading normal, with samples below the geometric plane mirrored
// across it (recoverBelowHemisphereSample()), so a direction is reached two ways.
float rt_ir_cosine(vec3 N, vec3 Ng, vec3 L) {
	float g = dot(Ng, L);
	if (g <= 0.0) {
		return 0.0;
	}
	float c = max(dot(N, L), 0.0);
#if RT_BELOW_HEMISPHERE_RECOVERY_ENABLED
	c += max(dot(N, L - 2.0 * g * Ng), 0.0);
#endif
	return c;
}


// Step 5, lean ReSTIR PG (Zeng, Kettunen, Wyman, Wu, Ramamoorthi, Yan and Lin, SIGGRAPH Asia 2025; docs/ideas/restir-pt.md):
// rendering/pathtracing/indirect_reuse_guiding. The directions the reuse passes finally keep at the camera hits (x1 to
// x2) are distributed as the product of incident light, BSDF and cosine there (the paper's section 3.3), so they are
// splatted, unweighted, into world cells (the radiance cache's cell rule, rt_rc_key()) and fitted each frame by one EM
// step to a mixture of two von Mises-Fisher lobes (the paper keeps four). The trace's next frame draws the camera hit's
// bounce from that mixture or from the BSDF with probability one half each, weighted by the mixture density (one-sample
// MIS, Veach and Guibas 1995). Rough reused surfaces only, where the marginal over outgoing directions matches the ideal
// (the paper's equation 24). The cells sit after the light remap in the reuse buffer: key, frame last written, the two
// lobes (mean, concentration, weight), the fitted sample count, the statistics carried over, and two accumulators of
// fixed-point statistics that turn every frame (the spatial pass adds to one, the next temporal pass folds it).
#define RT_IR_GUIDE_ENTRIES 32768u // must match RT_INDIRECT_REUSE_GUIDE_ENTRIES
#define RT_IR_GUIDE_UINTS 36u // must match RT_INDIRECT_REUSE_GUIDE_UINTS
#define RT_IR_GUIDE_PROBES 8u
#define RT_IR_GUIDE_ALPHA 0.5 // the chance a guided bounce follows the mixture (the paper's alpha)
#define RT_IR_GUIDE_MIN 8.0 // samples before a cell guides
#define RT_IR_GUIDE_KEEP 0.5 // share of the statistics a cell carries to the next frame
#define RT_IR_GUIDE_FIX 1024.0 // fixed-point steps per unit of responsibility
#define RT_IR_GUIDE_KAPPA_MAX 400.0
#define RT_IR_GUIDE_STALE 64u // frames unwritten before a cell is freed
#define RT_IR_GUIDE_ACC 20u // first accumulator; the second at + 8

uint rt_ir_guide_base() {
	uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
	return RT_IR_HEADER + pixels * (RT_IR_SLOTS * RT_IR_STRIDE + RT_IR_RECORD + rt_ir_pair_vis_uints()) +
			uint(RT_IR_PAIR_SIZE * RT_IR_PAIR_SIZE) * RT_IR_PAIR_UINTS + RT_IR_REMAP;
}

bool rt_ir_guiding() {
	return rt_ir_enabled() && (rt_ir_state() & 8u) != 0u &&
			uint(rt_ir.data.length()) >= rt_ir_guide_base() + RT_IR_GUIDE_ENTRIES * RT_IR_GUIDE_UINTS;
}

uint rt_ir_guide_frame() {
	return uint(get_rt_param(RT_PARAM_FRAME_INDEX));
}

// The cell's entry, or ~0u. p_claim takes an empty slot for a new cell.
uint rt_ir_guide_find(vec3 p, vec3 N, bool p_claim) {
	uint key = rt_rc_key(p, N);
	uint s = rt_rc_hash(key ^ 0x5bd1e995u) % RT_IR_GUIDE_ENTRIES;
	uint g = rt_ir_guide_base();
	for (uint i = 0u; i < RT_IR_GUIDE_PROBES; i++) {
		uint base = g + s * RT_IR_GUIDE_UINTS;
		uint k = rt_ir.data[rt_ir_phys(base)];
		if (k == key) {
			return base;
		}
		if (k == 0u) {
			if (!p_claim) {
				return ~0u;
			}
			uint was = atomicCompSwap(rt_ir.data[rt_ir_phys(base)], 0u, key);
			if (was == 0u || was == key) {
				return base;
			}
		}
		s = (s + 1u) % RT_IR_GUIDE_ENTRIES;
	}
	return ~0u;
}

// Duff et al., "Building an Orthonormal Basis, Revisited", JCGT 6(1), 2017.
void rt_ir_guide_basis(vec3 n, out vec3 t, out vec3 b) {
	float s = n.z >= 0.0 ? 1.0 : -1.0;
	float a = -1.0 / (s + n.z);
	float c = n.x * n.y * a;
	t = vec3(1.0 + s * n.x * n.x * a, s * c, -s * n.x);
	b = vec3(c, s + n.y * n.y * a, -n.y);
}

// The von Mises-Fisher density on the sphere, in a form that stays finite for large kappa (Jakob, "Numerically stable
// sampling of the von Mises Fisher distribution on S2", 2012).
float rt_ir_vmf_pdf(vec3 w, vec3 mu, float kappa) {
	if (kappa < 1e-3) {
		return 0.25 / PI;
	}
	return kappa / (2.0 * PI * (1.0 - exp(-2.0 * kappa))) * exp(kappa * (dot(w, mu) - 1.0));
}

vec3 rt_ir_vmf_sample(vec3 mu, float kappa, vec2 u) {
	float w = kappa < 1e-3 ? 1.0 - 2.0 * u.x : 1.0 + log(u.x + (1.0 - u.x) * exp(-2.0 * kappa)) / kappa;
	w = clamp(w, -1.0, 1.0);
	float r = sqrt(max(0.0, 1.0 - w * w));
	float phi = 2.0 * PI * u.y;
	vec3 t, b;
	rt_ir_guide_basis(mu, t, b);
	return normalize(r * cos(phi) * t + r * sin(phi) * b + w * mu);
}

struct IRGuide {
	vec3 mu[2];
	float kappa[2];
	float pi[2];
	float n; // samples the fit stands on
};

IRGuide rt_ir_guide_load(uint p_base) {
	IRGuide g;
	for (uint k = 0u; k < 2u; k++) {
		g.mu[k] = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(p_base + 2u + 3u * k)]);
		g.kappa[k] = uintBitsToFloat(rt_ir.data[rt_ir_phys(p_base + 3u + 3u * k)]);
		g.pi[k] = uintBitsToFloat(rt_ir.data[rt_ir_phys(p_base + 4u + 3u * k)]);
	}
	g.n = uintBitsToFloat(rt_ir.data[rt_ir_phys(p_base + 8u)]);
	return g;
}

float rt_ir_guide_pdf(IRGuide g, vec3 w) {
	return g.pi[0] * rt_ir_vmf_pdf(w, g.mu[0], g.kappa[0]) + g.pi[1] * rt_ir_vmf_pdf(w, g.mu[1], g.kappa[1]);
}

#if defined(RT_STAGE_RAYGEN)
// The spatial pass, once a pixel keeps its sample: its direction at x1 (E step: each lobe's responsibility under the
// cell's current fit; a cell not fitted yet splits the sphere by a tangent of its normal) into this frame's accumulator.
void rt_ir_guide_splat(vec3 x1, vec3 N, vec3 w) {
	uint base = rt_ir_guide_find(x1, N, true);
	if (base == ~0u) {
		return;
	}
	uint frame = rt_ir_guide_frame();
	rt_ir.data[rt_ir_phys(base + 1u)] = frame;
	IRGuide g = rt_ir_guide_load(base);
	float r0;
	if (g.n > 0.0) {
		float a = g.pi[0] * rt_ir_vmf_pdf(w, g.mu[0], g.kappa[0]);
		float c = g.pi[1] * rt_ir_vmf_pdf(w, g.mu[1], g.kappa[1]);
		r0 = a + c > 0.0 ? a / (a + c) : 0.5;
	} else {
		vec3 t, b;
		rt_ir_guide_basis(N, t, b);
		r0 = dot(w, t) >= 0.0 ? 1.0 : 0.0;
	}
	uint acc = base + RT_IR_GUIDE_ACC + 8u * (frame & 1u);
	for (uint k = 0u; k < 2u; k++) {
		float r = k == 0u ? r0 : 1.0 - r0;
		if (r <= 0.0) {
			continue;
		}
		atomicAdd(rt_ir.data[rt_ir_phys(acc + 4u * k)], uint(r * RT_IR_GUIDE_FIX + 0.5));
		ivec3 rw = ivec3(round(r * w * RT_IR_GUIDE_FIX));
		atomicAdd(rt_ir.data[rt_ir_phys(acc + 4u * k + 1u)], uint(rw.x));
		atomicAdd(rt_ir.data[rt_ir_phys(acc + 4u * k + 2u)], uint(rw.y));
		atomicAdd(rt_ir.data[rt_ir_phys(acc + 4u * k + 3u)], uint(rw.z));
	}
}

// The temporal pass, one cell a pixel: last frame's accumulator added to the carried statistics, then the M step (mean
// direction, the concentration from the mean resultant length r by Banerjee et al.'s approximation r(3 - r^2)/(1 - r^2),
// JMLR 6, 2005, the weight from the responsibility mass), as Ruppert et al.'s robust fitting (SIGGRAPH 2020) without
// its prior. A cell unwritten for RT_IR_GUIDE_STALE frames is freed.
void rt_ir_guide_fold(ivec2 p_pixel) {
	uint cell = uint(p_pixel.y) * RT_LAUNCH_SIZE.x + uint(p_pixel.x);
	if (cell >= RT_IR_GUIDE_ENTRIES) {
		return;
	}
	uint base = rt_ir_guide_base() + cell * RT_IR_GUIDE_UINTS;
	if (rt_ir.data[rt_ir_phys(base)] == 0u) {
		return;
	}
	uint frame = rt_ir_guide_frame();
	if (frame - rt_ir.data[rt_ir_phys(base + 1u)] > RT_IR_GUIDE_STALE) {
		for (uint i = 0u; i < RT_IR_GUIDE_UINTS; i++) {
			rt_ir.data[rt_ir_phys(base + i)] = 0u;
		}
		return;
	}
	uint acc = base + RT_IR_GUIDE_ACC + 8u * ((frame + 1u) & 1u); // last frame's
	float w[2];
	vec3 rw[2];
	for (uint k = 0u; k < 2u; k++) {
		uint a = acc + 4u * k;
		uint s = base + 12u + 4u * k; // carried statistics
		w[k] = RT_IR_GUIDE_KEEP * uintBitsToFloat(rt_ir.data[rt_ir_phys(s)]) + float(rt_ir.data[rt_ir_phys(a)]) / RT_IR_GUIDE_FIX;
		rw[k] = RT_IR_GUIDE_KEEP * uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(s + 1u)], rt_ir.data[rt_ir_phys(s + 2u)], rt_ir.data[rt_ir_phys(s + 3u)])) +
				vec3(int(rt_ir.data[rt_ir_phys(a + 1u)]), int(rt_ir.data[rt_ir_phys(a + 2u)]), int(rt_ir.data[rt_ir_phys(a + 3u)])) / RT_IR_GUIDE_FIX;
		rt_ir.data[rt_ir_phys(s)] = floatBitsToUint(w[k]);
		rt_ir.data[rt_ir_phys(s + 1u)] = floatBitsToUint(rw[k].x);
		rt_ir.data[rt_ir_phys(s + 2u)] = floatBitsToUint(rw[k].y);
		rt_ir.data[rt_ir_phys(s + 3u)] = floatBitsToUint(rw[k].z);
		for (uint i = 0u; i < 4u; i++) {
			rt_ir.data[rt_ir_phys(a + i)] = 0u;
		}
	}
	float total = w[0] + w[1];
	if (!(total > 0.0)) {
		rt_ir.data[rt_ir_phys(base + 8u)] = floatBitsToUint(0.0);
		return;
	}
	for (uint k = 0u; k < 2u; k++) {
		float len = length(rw[k]);
		float r = w[k] > 0.0 ? clamp(len / w[k], 0.0, 0.999) : 0.0;
		float kappa = min(r * (3.0 - r * r) / (1.0 - r * r), RT_IR_GUIDE_KAPPA_MAX);
		vec3 mu = len > 0.0 ? rw[k] / len : vec3(0.0, 0.0, 1.0);
		rt_ir.data[rt_ir_phys(base + 2u + 3u * k)] = rt_ir_pack_dir(mu);
		rt_ir.data[rt_ir_phys(base + 3u + 3u * k)] = floatBitsToUint(kappa);
		rt_ir.data[rt_ir_phys(base + 4u + 3u * k)] = floatBitsToUint(w[k] / total);
	}
	rt_ir.data[rt_ir_phys(base + 8u)] = floatBitsToUint(total);
}
#endif


#include "raytracing_restir_pt_inc.glsl"

#if defined(RT_STAGE_RAYGEN)
uint rt_ir_hash32(uint x) {
	x ^= x >> 16u;
	x *= 0x7feb352du;
	x ^= x >> 15u;
	x *= 0x846ca68bu;
	x ^= x >> 16u;
	return x;
}

// A new candidate's identity (never 0), kept by every copy a shift makes of it, so that the duplication count can
// tell copies of one initial candidate by one word (ReSTIR PT Enhanced, section 5, compares the random replay seeds;
// hybrid samples keep their path's seed, which serves the same). Reads the stream without drawing from it.
uint rt_ir_sample_id(uint p_rng, uint p_k) {
	return rt_ir_hash32(p_rng ^ rt_ir_hash32(p_k + 0x632be59bu)) | 1u;
}

struct IRReservoir {
	vec3 x1; // the surface it belongs to
	vec3 n1;
	vec3 dir; // from x1 to x2
	float dist; // to x2; 0: the sky (dir is the sample); -(i + 1): positional light i's sample (slice 4b)
	vec3 n2;
	vec2 u; // a light sample's random numbers (lights_sample_cone())
	vec3 L; // radiance from x2 towards x1; a light sample's: its transmittance from x1
	uint M;
	bool rough; // x2 may be reconnected to other surfaces
	float W; // contribution weight, area measure at x2 (solid angle for the sky)
	uint age; // frames the sample has been kept (RT_IR_AGE_MAX at most)
	float stagnancy; // smoothed age (final reservoirs only; see RT_IR_STAGNANCY_AGE)
	uint lobe_rng; // the random number state x1's lobe pick started from (step 3, random replay)
	// Step 3b-2, hybrid shift: x1's lobe replayed, then a reconnection at x3 (dir and dist reach x3, n2 is x3's
	// normal, L the radiance from x3 to x2). Its domain is x1's lobe numbers (primary sample space) times the area at
	// x3 (solid angle for the sky), where the shift's Jacobian is one.
	bool hybrid;
	vec3 F; // its contribution at its surface (x1's BSDF over its density included)
	uint seed; // the path's seed (per-segment streams, rt_ir_path_stream())
	// Its target at its own surface as rt_ir_target_own() gives it, kept from the pass that chose it so the next pass
	// need not evaluate it again (as RTXDI's ReSTIR PT keeps its reservoirs' targetFunction); < 0: not known.
	float t;
};

// Whether the sample carries light (a hybrid sample may carry x2's own with none from x3).
bool rt_ir_lit(IRReservoir r) {
	return r.hybrid ? luminance(r.F) > 0.0 : luminance(r.L) > 0.0;
}

uint rt_ir_path_stream(uint p_seed, uint p_segment) {
	return pcg_hash(p_seed ^ (p_segment * 0x9e3779b9u));
}

// A first hit as the reuse sees it (its record): shading frame, direction to the eye and the material,
// whose BSDF (all lobes but transmission and back light, which such surfaces lack) weighs a sample.
struct IRSurface {
	vec3 N;
	vec3 Ng;
	vec3 V;
	MaterialProperties mat;
	bool lights; // its positional lights are shaded from the reservoirs (rt_pt_defers_lights())
	uint shadow_mask; // its shadow rays' receiver mask
	uint layers; // its instance layers (which lights reach it)
	vec3 offset; // from x1 to its shadow rays' origin
};

IRSurface rt_ir_surface(ivec2 p_pixel) {
	uint b = rt_ir_record_base(p_pixel);
	IRSurface s;
	s.N = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	s.Ng = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 3u)]);
	s.V = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 7u)]);
	vec2 rg = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 10u)]);
	vec2 b_metal = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 11u)]);
	vec2 dz_f0 = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 5u)]);
	vec2 w_rough = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 1u)]);
	vec2 ec_rg = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 12u)]);
	uint ec_b_modes = rt_ir.data[rt_ir_phys(b + 13u)];
	vec2 ec_b = unpackHalf2x16(ec_b_modes & 0xFFFFu);
	uint modes = ec_b_modes >> 16u;
	s.mat.baseColor = vec3(rg, b_metal.x);
	s.mat.metalness = b_metal.y;
	s.mat.emissive = vec3(0.0);
	s.mat.roughness = w_rough.y;
	s.mat.dielectricF0 = dz_f0.y;
	s.mat.transmissivness = 0.0;
	s.mat.opacity = 1.0;
	s.mat.energyCompensation = vec3(ec_rg, ec_b.x);
	s.mat.backlight = vec3(0.0);
	s.mat.diffuseMode = modes & 0xFFu;
	s.mat.specularMode = (modes >> 8u) & 0xFFu;
	s.mat.clearcoat = 0.0; // rt_pt_x1_eligible()
	s.mat.clearcoatAlpha = 0.0;
	s.mat.coatNormal = s.N;
	s.mat.specularNormal = vec3(0.0);
	s.mat.subsurface = 0.0;
	s.mat.hair = 0.0;
	s.mat.hairSigmaA = vec3(0.0);
	s.mat.hairTangent = vec3(1.0, 0.0, 0.0);
	s.mat.hairPlaneNormal = s.Ng;
	s.mat.hairParams = vec4(0.3, 0.3, 2.0, 0.0);
	s.mat.hairCards = false;
	s.mat.anisotropy = 0.0;
	s.mat.anisoTangent = vec3(1.0, 0.0, 0.0);
	uint lw = rt_ir.data[rt_ir_phys(b + 23u)];
	s.lights = (lw & 0x80000000u) != 0u;
	s.shadow_mask = lw & 0xFFu;
	s.layers = (lw >> 8u) & 0xFFFFFu;
	s.offset = s.lights ? vec3(unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 24u)]), unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 22u)]).y) : vec3(0.0);
	return s;
}

// The surface's BSDF times the cosine for light arriving along L (evalCombinedBRDFSeparate(), as the trace's
// light samples weigh it); nothing from below the geometric plane.
vec3 rt_ir_f(IRSurface s, vec3 L) {
	if (dot(s.Ng, L) <= 0.0) {
		return vec3(0.0);
	}
	vec3 d;
	vec3 sp;
	evalCombinedBRDFSeparate(s.N, L, s.V, s.mat, d, sp);
	return max(d + sp, vec3(0.0));
}

uint rt_ir_base(uint p_slot, ivec2 p_pixel) {
	uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
	return RT_IR_VRES | (((p_slot * pixels + rt_reuse_index(p_pixel)) & 0x3FFFFFFu) << 4u); // rt_ir_phys()
}

// Radiance in 32 bits: RGB9E5, three 9-bit mantissas over a shared 5-bit exponent (EXT_texture_shared_exponent), as
// RTXDI keeps radiance in 32 bits. Rounded to nearest, so a value read and stored again is unchanged (a reservoir keeps
// its sample for many frames); every channel to 1/512 of the largest. Ward's LogLuv32, RTXDI's choice, was tried
// first: its chromaticity steps fall outside the gamut on saturated light, and clamping them darkened 1 spp night shots
// by 0.4% as samples were stored frame after frame.
uint rt_ir_pack_rgb(vec3 c) {
	c = clamp(c, vec3(0.0), vec3(65408.0));
	float m = max(c.r, max(c.g, c.b));
	if (!(m > 0.0)) {
		return 0u;
	}
	int e = max(-16, int(floor(log2(m)))) + 16; // exponent with bias 15, plus one
	float denom = exp2(float(e - 24));
	if (floor(m / denom + 0.5) >= 512.0) {
		denom *= 2.0;
		e++;
	}
	uvec3 q = uvec3(min(floor(c / denom + 0.5), vec3(511.0)));
	return q.r | (q.g << 9u) | (q.b << 18u) | (uint(e) << 27u);
}

vec3 rt_ir_unpack_rgb(uint p) {
	return vec3(uvec3(p, p >> 9u, p >> 18u) & 0x1FFu) * exp2(float(int(p >> 27u) - 24));
}

IRReservoir rt_ir_load(uint p_slot, ivec2 p_pixel) {
	uint b = rt_ir_base(p_slot, p_pixel);
	IRReservoir r;
	r.x1 = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b)], rt_ir.data[rt_ir_phys(b + 1u)], rt_ir.data[rt_ir_phys(b + 2u)]));
	r.n1 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 3u)]);
	r.dir = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 4u)]);
	r.dist = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 5u)]);
	r.n2 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 6u)]);
	r.u = r.dist < 0.0 ? unpackUnorm2x16(rt_ir.data[rt_ir_phys(b + 6u)]) : vec2(0.0);
	r.L = rt_ir_unpack_rgb(rt_ir.data[rt_ir_phys(b + 7u)]);
	r.W = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 8u)]);
	uint f = rt_ir.data[rt_ir_phys(b + 9u)];
	r.M = f & 0xFFu;
	r.age = (f >> RT_IR_AGE_SHIFT) & RT_IR_AGE_MAX;
	r.rough = (f & RT_IR_ROUGH_BIT) != 0u;
	r.hybrid = (f & RT_IR_HYBRID_BIT) != 0u;
	uint st = f >> RT_IR_STAGNANCY_SHIFT;
	r.stagnancy = st == RT_IR_STAGNANCY_NONE ? -1.0 : float(st) / float(RT_IR_STAGNANCY_NONE - 1u);
	// Word 10: a hybrid sample's contribution (its own target is that's luminance), else the own target.
	r.F = r.hybrid ? rt_ir_unpack_rgb(rt_ir.data[rt_ir_phys(b + 10u)]) : vec3(0.0);
	r.t = r.hybrid ? luminance(r.F) : uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 10u)]);
	r.lobe_rng = rt_ir.data[rt_ir_phys(b + 11u)];
	r.seed = rt_ir.data[rt_ir_phys(b + 12u)];
	return r;
}

void rt_ir_store(uint p_slot, ivec2 p_pixel, IRReservoir r) {
	uint b = rt_ir_base(p_slot, p_pixel);
	bool has = r.W > 0.0 && !isinf(r.W) && !isnan(r.W) && all(lessThan(r.L, vec3(65000.0)));
	rt_ir.data[rt_ir_phys(b)] = floatBitsToUint(r.x1.x);
	rt_ir.data[rt_ir_phys(b + 1u)] = floatBitsToUint(r.x1.y);
	rt_ir.data[rt_ir_phys(b + 2u)] = floatBitsToUint(r.x1.z);
	rt_ir.data[rt_ir_phys(b + 3u)] = rt_ir_pack_dir(r.n1);
	rt_ir.data[rt_ir_phys(b + 4u)] = rt_ir_pack_dir(r.dir);
	rt_ir.data[rt_ir_phys(b + 5u)] = floatBitsToUint(r.dist);
	rt_ir.data[rt_ir_phys(b + 6u)] = r.dist < 0.0 ? packUnorm2x16(r.u) : rt_ir_pack_dir(r.n2);
	rt_ir.data[rt_ir_phys(b + 7u)] = has ? rt_ir_pack_rgb(r.L) : 0u;
	rt_ir.data[rt_ir_phys(b + 8u)] = floatBitsToUint(has ? r.W : 0.0);
	uint st = r.stagnancy < 0.0 ? RT_IR_STAGNANCY_NONE : uint(round(clamp(r.stagnancy, 0.0, 1.0) * float(RT_IR_STAGNANCY_NONE - 1u)));
	rt_ir.data[rt_ir_phys(b + 9u)] = min(r.M, 255u) | (min(r.age, RT_IR_AGE_MAX) << RT_IR_AGE_SHIFT) | (r.rough ? RT_IR_ROUGH_BIT : 0u) |
			(r.hybrid ? RT_IR_HYBRID_BIT : 0u) | (st << RT_IR_STAGNANCY_SHIFT);
	rt_ir.data[rt_ir_phys(b + 10u)] = r.hybrid ? (has ? rt_ir_pack_rgb(r.F) : 0u) : floatBitsToUint(has && r.t >= 0.0 ? r.t : -1.0);
	rt_ir.data[rt_ir_phys(b + 11u)] = r.lobe_rng;
	rt_ir.data[rt_ir_phys(b + 12u)] = has ? r.seed : 0u;
}

// Last frame's reservoir at p_pixel, if its surface matches this one (seen where it was last frame).
bool rt_ir_load_prev(ivec2 p_pixel, vec3 p_prev_pos, vec3 N, float p_eye_dist, out IRReservoir r) {
	if (!rt_prev_inside(p_pixel)) {
		return false;
	}
	r = rt_ir_load(1u - (rt_ir_state() & 1u), p_pixel);
	return r.M > 0u && dot(r.n1, N) >= RT_IR_NORMAL && abs(dot(N, r.x1 - p_prev_pos)) <= RT_IR_PLANE * p_eye_dist;
}

// History cap for the temporal reservoir r found at p_pixel last frame, lowered where its sample has been
// copied to many pixels around it (ReSTIR PT Enhanced, section 5: c_cap = lerp(20, 1, D^0.1), D the share
// of the 17 x 17 pixels around holding the same sample). A copy of a bright sample spreads by spatial
// reuse into a blotch that lingers for frames; capping its history lets fresh samples replace it. D is
// estimated from RT_IR_DUP_TAPS random pixels of the window; copies share the identity the candidate got when it
// was made (rt_ir_sample_id()).
#define RT_IR_DUP_TAPS 16u
uint rt_ir_decorrelated_cap(ivec2 p_pixel, IRReservoir r, inout uint rng) {
	if (!(r.W > 0.0) || r.seed == 0u) {
		return RT_IR_M_CAP;
	}
	uint slot = 1u - (rt_ir_state() & 1u);
	uint same = 0u;
	for (uint i = 0u; i < RT_IR_DUP_TAPS; i++) {
		ivec2 q = p_pixel + ivec2(int(rand(rng) * 17.0) - 8, int(rand(rng) * 17.0) - 8);
		bool inside = q != p_pixel && rt_prev_inside(q); // last frame's pixels
		// One word a tap: the copy's identity (rt_ir_store() writes 0 for an empty reservoir).
		same += inside && rt_ir.data[rt_ir_phys(rt_ir_base(slot, q) + 12u)] == r.seed ? 1u : 0u;
	}
	float D = float(same) / float(RT_IR_DUP_TAPS);
	return uint(round(mix(float(RT_IR_M_CAP), 1.0, pow(D, 0.1))));
}

// A light sample's unshadowed contribution at the surface p_s at x (slice 4b, rt_pt_light_unshadowed()); r_dir and
// r_dist: its shadow ray.
vec3 rt_ir_light(IRReservoir r, vec3 x, IRSurface p_s, out vec3 r_dir, out float r_dist) {
	uint light = uint(-r.dist) - 1u;
	if (light >= uint(get_rt_param(RT_PARAM_LIGHT_COUNT))) {
		r_dir = p_s.N;
		r_dist = 0.0;
		return vec3(0.0);
	}
	return rt_pt_light_unshadowed(lights_get(light), x + p_s.offset, p_s.N, p_s.Ng, p_s.V, p_s.mat, r.u, p_s.layers, r_dir, r_dist);
}

// The target of sample r at the surface p_s at x, in area measure at x2 (solid angle for the sky): the
// luminance of the light the surface's BSDF sends to the eye from it. r_dir and r_dist: x to x2.
vec3 rt_ir_target_rgb(IRReservoir r, vec3 x, IRSurface p_s, out vec3 r_dir, out float r_dist) {
	if (r.hybrid) {
		// A hybrid sample: its value at its own surface; at another one the callers weigh it by the shift's ratio
		// (rt_ir_target_seen(), the pair pass). r_dir and r_dist: x to x3.
		r_dir = r.dir;
		r_dist = 0.0;
		if (r.dist > 0.0) {
			vec3 d = r.x1 + r.dir * r.dist - x;
			r_dist = length(d);
			r_dir = r_dist > 0.0 ? d / r_dist : r.dir;
		}
		return r.F;
	}
	if (r.dist < 0.0) {
		// A light sample: unshadowed, and nothing where the surface keeps its lights in the trace.
		vec3 c = rt_ir_light(r, x, p_s, r_dir, r_dist);
		return p_s.lights ? c : vec3(0.0);
	}
	if (r.dist <= 0.0) {
		r_dir = r.dir;
		r_dist = 0.0;
		return rt_ir_f(p_s, r.dir) * r.L;
	}
	vec3 x2 = r.x1 + r.dir * r.dist;
	vec3 d = x2 - x;
	float d2 = dot(d, d);
	if (d2 < 1e-8) {
		r_dir = r.dir;
		r_dist = 0.0;
		return vec3(0.0);
	}
	r_dist = sqrt(d2);
	r_dir = d / r_dist;
	return rt_ir_f(p_s, r_dir) * r.L * (abs(dot(r.n2, r_dir)) / d2);
}

float rt_ir_target(IRReservoir r, vec3 x, IRSurface p_s, out vec3 r_dir, out float r_dist) {
	return luminance(rt_ir_target_rgb(r, x, p_s, r_dir, r_dist));
}

// Step 4 (vector weights): r's value at a surface from its target's colour there (rt_ir_target_rgb()) and p_vis, the
// transmittance, or for a hybrid sample the shift's ratio over its own target.
vec3 rt_ir_shifted_rgb(IRReservoir r, vec3 p_target_rgb, vec3 p_vis) {
	return r.hybrid ? luminance(p_target_rgb) * p_vis : p_target_rgb * p_vis;
}


// Whether x2 may be reconnected to from nearby surfaces: the dual ray footprint test of ReSTIR PT Enhanced
// (Lin, Kettunen and Wyman, I3D 2026, eq. 5) in place of a fixed roughness. The area x2 stands for when
// sampled from x1 (1 / (p(w1) G(x1 -> x2)), the cosine lobe's density) and the area x1 stands for when
// traced back from x2 (1 / (p(w2) G(x2 -> x1)), with x2's GGX peak density 1 / (4 pi alpha^2) as its
// lobe) must both reach a small multiple of the primary hit's footprint (distance to the eye squared over
// its cosine). A far glossy x2 passes, a near one or a corner does not. Since slice 4a x1 may be glossy: a metal
// x1 (no diffuse lobe) samples x2 through its GGX lobe, so its peak density 1 / (4 pi alpha1^2) stands in for the
// cosine lobe's (the paper's test at x1); a dielectric x1 keeps the cosine lobe, which its mixture always holds.
// p_pixel: the surface x1 belongs to; p_rough2: x2's roughness.
bool rt_ir_reconnectable_at(ivec2 p_pixel, vec3 x0, vec3 x1, vec3 x2, vec3 n2, float p_rough2) {
	uint b = rt_ir_record_base(p_pixel);
	vec3 N = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	vec3 Ng = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 3u)]);
	float rough2 = p_rough2;
	vec3 d = x2 - x1;
	float d2 = dot(d, d);
	vec3 e = x0 - x1;
	float e2 = dot(e, e);
	if (!(d2 > 1e-8) || !(e2 > 1e-8)) {
		return false;
	}
	vec3 w = d * inversesqrt(d2);
	float c1 = rt_ir_cosine(N, Ng, w);
	float c2 = abs(dot(n2, w));
	float c0 = max(abs(dot(N, e * inversesqrt(e2))), 1e-3);
	float rhs = RT_IR_FOOTPRINT_C * 4.0 * PI * e2 / c0;
	float footprint = PI * d2 / max(c1 * c2, 1e-8);
	if (unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 11u)]).y >= 0.5) {
		float r1 = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 1u)]).y;
		float a1 = r1 * r1;
		footprint = 4.0 * PI * a1 * a1 * d2 / max(c2, 1e-8);
	}
	float a = rough2 * rough2;
	float footprint_back = 4.0 * PI * a * a * d2 / max(c1, 1e-8);
	return min(footprint, footprint_back) >= rhs;
}

bool rt_ir_reconnectable(vec3 x0, vec3 x1, vec3 x2, vec3 n2) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	return rt_ir_reconnectable_at(pixel, x0, x1, x2, n2, uintBitsToFloat(rt_ir.data[rt_ir_phys(rt_ir_record_base(pixel) + 6u)]));
}

// Step 3b-2: whether the edge from a rough x2 to x3 may be reconnected (the reconnection vertex of a hybrid shift),
// the same footprint test with x2's lobe taken as the cosine lobe (x2 is rough, rt_pt_x2_hybrid()) against the
// footprint of p_pixel's camera hit. Always for the sky.
bool rt_ir_edge_reconnectable(ivec2 p_pixel, vec3 x0, vec3 x1, vec3 x2, vec3 n2, bool p_x3_hit, vec3 x3, vec3 n3) {
	if (!p_x3_hit) {
		return true;
	}
	uint b = rt_ir_record_base(p_pixel);
	vec3 N = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	vec3 e = x0 - x1;
	float e2 = dot(e, e);
	vec3 d = x3 - x2;
	float d2 = dot(d, d);
	if (!(d2 > 1e-8) || !(e2 > 1e-8)) {
		return false;
	}
	vec3 w = d * inversesqrt(d2);
	float c0 = max(abs(dot(N, e * inversesqrt(e2))), 1e-3);
	float footprint = PI * d2 / max(abs(dot(n2, w)) * abs(dot(n3, w)), 1e-8);
	return footprint >= RT_IR_FOOTPRINT_C * 4.0 * PI * e2 / c0;
}

// The target of r at its own surface, as seen from there: a light sample carries its transmittance.
float rt_ir_target_own(IRReservoir r, vec3 x, IRSurface p_s, out vec3 r_dir, out float r_dist) {
	float t = rt_ir_target(r, x, p_s, r_dir, r_dist);
	return r.dist < 0.0 ? t * luminance(r.L) : t;
}

// Variable rate ray tracing (Olejnik, "Variable Rate Ray Tracing in Call of Duty: Modern Warfare 4", SIGGRAPH 2026
// Advances in Real-Time Rendering): a fixed budget of rays, fewer where the history is settled. Each pixel requests a
// rate from its reprojected reservoir, in one of three buckets: none or young history 1 (kept whole), a history at
// the M cap RT_IR_RATE_SETTLED. Under 1, the camera hit is traced and the diffuse bounce only with that chance; a
// bounce not traced is a null candidate and traced ones weigh 1 / rate, so the reservoir stays unbiased (Talbot et al.
// 2005; Bitterli et al. 2020) and the reuse fills in the pixel. MW4 also traces extra rays where history is missing,
// rebalancing them across threads; here a pixel's extra samples hold its whole warp, which cost 60% more trace time on
// lavapipe at a budget of 1.5 for a worse image, so rates stay at most 1. The balancer keeps the mean cost at the
// budget (rendering/pathtracing/indirect_reuse_variable_rate_budget): one pixel in 16 counts its bucket, and every
// pixel solves for the scale of the requests that meets the budget over last frame's counts (MW4 balances within the
// frame; a frame's delay saves a pass). The fraction is decided against interleaved gradient noise (Jimenez 2014), as
// MW4 thresholds blue noise.
#define RT_IR_RATE_SETTLED 0.25
#define RT_IR_RATE_MIN 0.125 // every pixel's bounce stays traced now and then: a rate near 0 starves its reservoir
#define RT_IR_RATE_BOUNCE_COST 0.5 // share of a sample's cost past its camera hit (the radiance cache ends most at x2)

float rt_ir_rate_budget() {
	return float((rt_ir_state() >> 9u) & 63u) / 16.0;
}

float rt_ir_rate_noise(uvec2 p_pixel) {
	vec2 p = vec2(p_pixel) + 5.588238 * float(uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 63u);
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// The expected cost of rate e (at most 1), in samples.
float rt_ir_rate_cost(float e) {
	return 1.0 - RT_IR_RATE_BOUNCE_COST * (1.0 - e);
}

// The chance this pixel traces its diffuse bounce, for its camera hit x1 (the hit wrote its surface record).
float rt_ir_rate(vec3 x1, float p_eye_dist) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint state = rt_ir_state();
	uint b = rt_ir_record_base(pixel);
	vec3 N = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	vec2 d_xy = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 4u)]);
	vec2 d_z = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 5u)]);
	vec3 prev_pos = x1 + vec3(d_xy, d_z.x);
	vec2 prev_px = rt_prev_pixel(pixel, rt_motion_vector(x1, prev_pos));
	IRReservoir prev;
	bool has_prev = (state & 2u) != 0u && rt_ir_load_prev(ivec2(floor(prev_px)), prev_pos, N, p_eye_dist, prev);
	bool settled = has_prev && prev.M >= RT_IR_M_CAP;
	uint parity = uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 1u;
	if (((pixel.x | pixel.y) & 3) == 0) {
		atomicAdd(rt_ir.data[rt_ir_phys(4u + 3u * parity + (settled ? 2u : 1u))], 1u);
	}
	uint last = 4u + 3u * (1u - parity);
	float n_young = float(rt_ir.data[rt_ir_phys(last + 1u)]);
	float n_settled = float(rt_ir.data[rt_ir_phys(last + 2u)]);
	float budget = rt_ir_rate_budget();
	if (n_settled <= 0.0) {
		return 1.0;
	}
	// Young pixels trace whole (cost 1); settled ones get the rate e whose mean cost meets the budget.
	float n = n_young + n_settled;
	float e = (budget * n - n_young) / n_settled; // the settled pixels' mean cost
	e = 1.0 - (1.0 - e) / RT_IR_RATE_BOUNCE_COST; // the rate with that cost
	return settled ? clamp(e, RT_IR_RATE_MIN, 1.0) : 1.0;
}

// The first bounce of each sample whose camera ray's first hit took the diffuse lobe, as
// candidates for this frame's reservoir (resampled importance sampling, Talbot et al. 2005).
struct IRFresh {
	// The candidate chosen waits in this frame's slot (rt_ir_fresh_keep()), not in registers: kept in registers it was
	// live across every trace of the pixel's samples, 33 values the raygen saved and restored around each ray (the
	// RT live state Indiana Jones cut, NVIDIA 2025; docs/ideas/pt-register-survey.md).
	float w_sum;
	float t; // its target
	uint k; // candidates
	float rate; // the chance this sample's bounce was traced (rt_ir_rate(); 1: always)
};

IRFresh rt_ir_fresh_init() {
	IRFresh f;
	f.w_sum = 0.0;
	f.t = 0.0;
	f.k = 0u;
	f.rate = 1.0;
	return f;
}

// Step 3b-2's capture of a hybrid candidate, kept in the pixel's temporal slot while the trace runs (the temporal pass
// writes that slot only after the trace, and no other pixel reads it before then): x2's own light E2 (word 0, packed),
// then x3, its normal and the direction to it (words 1-5), the radiance and throughput where the second bounce began
// (words 6-11).
// The trace's own sample state, from the camera hit to the end of the sample (record words 30-42): x1, then the
// light and throughput the path had after it and the bounce's direction, then the point the bounce reached and its
// normal. Kept in memory, not registers: as registers they were live across every later trace of the path, which
// the raygen saved and restored around each ray (RT live state; the cut Indiana Jones made, NVIDIA 2025). The same
// invocation writes and reads them, in program order.
void rt_ir_keep_x1(vec3 x1) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 30u;
	rt_ir.data[rt_ir_phys(b)] = floatBitsToUint(x1.x);
	rt_ir.data[rt_ir_phys(b + 1u)] = floatBitsToUint(x1.y);
	rt_ir.data[rt_ir_phys(b + 2u)] = floatBitsToUint(x1.z);
}

vec3 rt_ir_kept_x1() {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 30u;
	return uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b)], rt_ir.data[rt_ir_phys(b + 1u)], rt_ir.data[rt_ir_phys(b + 2u)]));
}

void rt_ir_keep_bounce(vec3 p_radiance, vec3 p_throughput, vec3 p_dir) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 33u;
	rt_ir.data[rt_ir_phys(b)] = floatBitsToUint(p_radiance.r);
	rt_ir.data[rt_ir_phys(b + 1u)] = floatBitsToUint(p_radiance.g);
	rt_ir.data[rt_ir_phys(b + 2u)] = floatBitsToUint(p_radiance.b);
	rt_ir.data[rt_ir_phys(b + 3u)] = packHalf2x16(p_throughput.rg); // fp16, as the registers held it
	rt_ir.data[rt_ir_phys(b + 4u)] = packHalf2x16(vec2(p_throughput.b, 0.0));
	rt_ir.data[rt_ir_phys(b + 5u)] = rt_ir_pack_dir(p_dir);
}

void rt_ir_kept_bounce(out vec3 r_radiance, out vec3 r_throughput, out vec3 r_dir) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 33u;
	r_radiance = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b)], rt_ir.data[rt_ir_phys(b + 1u)], rt_ir.data[rt_ir_phys(b + 2u)]));
	r_throughput = vec3(unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 3u)]), unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 4u)]).x);
	r_dir = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 5u)]);
}

void rt_ir_keep_x2(vec3 x2, vec3 n2) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 39u;
	rt_ir.data[rt_ir_phys(b)] = floatBitsToUint(x2.x);
	rt_ir.data[rt_ir_phys(b + 1u)] = floatBitsToUint(x2.y);
	rt_ir.data[rt_ir_phys(b + 2u)] = floatBitsToUint(x2.z);
	rt_ir.data[rt_ir_phys(b + 3u)] = rt_ir_pack_dir(n2);
}

void rt_ir_kept_x2(out vec3 r_x2, out vec3 r_n2) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 39u;
	r_x2 = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b)], rt_ir.data[rt_ir_phys(b + 1u)], rt_ir.data[rt_ir_phys(b + 2u)]));
	r_n2 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 3u)]);
}

void rt_ir_hybrid_keep_E2(vec3 E2) {
	rt_ir.data[rt_ir_phys(rt_ir_base(RT_IR_TEMPORAL_SLOT, ivec2(RT_LAUNCH_ID.xy)))] = rt_ir_pack_rgb(E2);
}

void rt_ir_hybrid_keep_x3(vec3 x3, vec3 n3, vec3 dir2, vec3 p_radiance, vec3 p_throughput) {
	uint b = rt_ir_base(RT_IR_TEMPORAL_SLOT, ivec2(RT_LAUNCH_ID.xy));
	rt_ir.data[rt_ir_phys(b + 1u)] = floatBitsToUint(x3.x);
	rt_ir.data[rt_ir_phys(b + 2u)] = floatBitsToUint(x3.y);
	rt_ir.data[rt_ir_phys(b + 3u)] = floatBitsToUint(x3.z);
	rt_ir.data[rt_ir_phys(b + 4u)] = rt_ir_pack_dir(n3);
	rt_ir.data[rt_ir_phys(b + 5u)] = rt_ir_pack_dir(dir2);
	rt_ir.data[rt_ir_phys(b + 6u)] = floatBitsToUint(p_radiance.r);
	rt_ir.data[rt_ir_phys(b + 7u)] = floatBitsToUint(p_radiance.g);
	rt_ir.data[rt_ir_phys(b + 8u)] = floatBitsToUint(p_radiance.b);
	rt_ir.data[rt_ir_phys(b + 9u)] = floatBitsToUint(p_throughput.r);
	rt_ir.data[rt_ir_phys(b + 10u)] = floatBitsToUint(p_throughput.g);
	rt_ir.data[rt_ir_phys(b + 11u)] = floatBitsToUint(p_throughput.b);
}

void rt_ir_hybrid_kept(out vec3 E2, out vec3 x3, out vec3 n3, out vec3 dir2, out vec3 r_radiance, out vec3 r_throughput) {
	uint b = rt_ir_base(RT_IR_TEMPORAL_SLOT, ivec2(RT_LAUNCH_ID.xy));
	E2 = rt_ir_unpack_rgb(rt_ir.data[rt_ir_phys(b)]);
	x3 = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 1u)], rt_ir.data[rt_ir_phys(b + 2u)], rt_ir.data[rt_ir_phys(b + 3u)]));
	n3 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 4u)]);
	dir2 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 5u)]);
	r_radiance = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 6u)], rt_ir.data[rt_ir_phys(b + 7u)], rt_ir.data[rt_ir_phys(b + 8u)]));
	r_throughput = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 9u)], rt_ir.data[rt_ir_phys(b + 10u)], rt_ir.data[rt_ir_phys(b + 11u)]));
}

// The reservoir a pixel without a candidate stores (its x1, n1, M and W are set by rt_ir_write_initial()).
IRReservoir rt_ir_fresh_none() {
	IRReservoir r;
	r.x1 = vec3(0.0);
	r.n1 = vec3(0.0, 0.0, 1.0);
	r.dir = vec3(0.0, 0.0, 1.0);
	r.dist = 0.0;
	r.n2 = vec3(0.0, 0.0, 1.0);
	r.u = vec2(0.0);
	r.L = vec3(0.0);
	r.M = 1u;
	r.rough = false;
	r.W = 0.0;
	r.age = 0u;
	r.stagnancy = 0.0;
	r.lobe_rng = 0u;
	r.hybrid = false;
	r.F = vec3(0.0);
	r.seed = 0u;
	r.t = -1.0;
	return r;
}

// Keeps candidate c as the one chosen so far, in this frame's slot of the pixel (the trace alone writes it; the reuse
// passes read it after). W = 1 marks a candidate rt_ir_store() keeps whole (its light below the packing's range).
void rt_ir_fresh_keep(IRReservoir c) {
	c.W = 1.0;
	rt_ir_store(rt_ir_state() & 1u, ivec2(RT_LAUNCH_ID.xy), c);
}

// One candidate: the bounce along p_dir from x1, which reached x2 (p_has_x2) or the sky, and the
// radiance p_L that came back. p_traced false: the path ended before the bounce (L = 0).
void rt_ir_fresh_add(inout IRFresh f, vec3 x1, bool p_traced, vec3 p_dir, bool p_has_x2, vec3 x2, vec3 n2, bool p_rough, vec3 p_L, inout uint rng) {
	f.k++;
	if (!p_traced || luminance(p_L) <= 0.0) {
		return;
	}
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	IRSurface surf = rt_ir_surface(ivec2(RT_LAUNCH_ID.xy));
	vec3 N = surf.N;
	IRReservoir c;
	c.x1 = x1;
	c.n1 = N;
	c.M = 1u;
	c.rough = p_rough;
	c.L = p_L;
	c.n2 = p_has_x2 ? n2 : N;
	c.u = vec2(0.0);
	c.dir = p_dir;
	c.dist = 0.0;
	c.W = 0.0;
	c.age = 0u;
	c.stagnancy = 0.0;
	c.lobe_rng = rt_ir.data[rt_ir_phys(b + 25u)];
	c.hybrid = false;
	c.F = vec3(0.0);
	c.seed = rt_ir_sample_id(rng, f.k);
	c.t = -1.0;
	// The path's density for the direction (all the surface's lobes, surface_continuation_pdf(), recorded by the
	// hit), in area measure at x2 when it reached a surface.
	float pdf = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 14u)]);
	if (!(pdf > 0.0)) {
		return;
	}
	float inv_pdf = 1.0 / pdf;
	if (p_has_x2) {
		vec3 d = x2 - x1;
		float d2 = dot(d, d);
		if (d2 <= 1e-8) {
			return;
		}
		c.dist = sqrt(d2);
		c.dir = d / c.dist;
		float c2 = abs(dot(n2, c.dir));
		if (c2 <= 1e-4) {
			return;
		}
		inv_pdf = d2 / (pdf * c2);
	}
	vec3 dir_q;
	float dist_q;
	float t = rt_ir_target(c, x1, surf, dir_q, dist_q);
	float w = t * inv_pdf / f.rate; // a bounce traced with chance rate, else a null candidate: unbiased RIS
	if (!(w > 0.0) || isinf(w)) {
		return;
	}
	f.w_sum += w;
	if (rand(rng) * f.w_sum < w) {
		rt_ir_fresh_keep(c);
		f.t = t;
	}
}

// Slice 4b: the positional light sample the camera hit took this sample (rt_pt_x1_lights()), for a sample shaded
// from the reservoirs: what it added comes back out of p_radiance, and it becomes a candidate beside the sample's
// bounce (rt_ir_fresh_add(), which counts the sample). The two sample disjoint sets of paths, a light reached by
// a shadow ray or a surface reached by a bounce (positional lights are never hit by rays), so each candidate's
// weight over its own strategy is one over the samples.
// The positional light sample's light, taken back out of the sample's radiance (the trace's part of
// rt_ir_fresh_add_light()).
void rt_ir_take_light(inout vec3 p_radiance) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	uint word = rt_ir.data[rt_ir_phys(b + 15u)];
	if ((word & 0x80000000u) == 0u) {
		return;
	}
	vec3 throughput = vec3(unpackHalf2x16(rt_ir.data[rt_ir_phys(b)]), unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 1u)]).x);
	vec3 added = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 18u)], rt_ir.data[rt_ir_phys(b + 19u)], rt_ir.data[rt_ir_phys(b + 20u)]));
	p_radiance -= throughput * added;
}

// Its candidate (the rest of rt_ir_fresh_add_light()), from the record alone.
void rt_ir_light_candidate(inout IRFresh f, vec3 x1, inout uint rng) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	uint word = rt_ir.data[rt_ir_phys(b + 15u)];
	if ((word & 0x80000000u) == 0u) {
		return;
	}
	vec3 added = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 18u)], rt_ir.data[rt_ir_phys(b + 19u)], rt_ir.data[rt_ir_phys(b + 20u)]));
	uint light = word & 0xFFFFu;
	float pdf = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 17u)]);
	if (light == 0u || !(pdf > 0.0) || !(max(added.r, max(added.g, added.b)) > 0.0)) {
		return; // none, blocked, or nothing towards the eye: no candidate
	}
	IRSurface surf = rt_ir_surface(ivec2(RT_LAUNCH_ID.xy));
	IRReservoir c;
	c.x1 = x1;
	c.n1 = surf.N;
	c.dir = surf.N;
	c.dist = -float(light);
	c.n2 = surf.N;
	c.u = unpackUnorm2x16(rt_ir.data[rt_ir_phys(b + 16u)]);
	c.L = vec3(unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 21u)]), unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 22u)]).x);
	c.M = 1u;
	c.rough = true; // a light sample moves to any surface
	c.W = 0.0;
	c.age = 0u;
	c.stagnancy = 0.0;
	c.lobe_rng = 0u;
	c.hybrid = false;
	c.F = vec3(0.0);
	c.seed = rt_ir_sample_id(rng, f.k + 0x10000u);
	c.t = -1.0;
	vec3 d;
	float dd;
	float t = rt_ir_target_own(c, x1, surf, d, dd);
	float w = t / pdf;
	if (!(w > 0.0) || isinf(w)) {
		return;
	}
	f.w_sum += w;
	if (rand(rng) * f.w_sum < w) {
		rt_ir_fresh_keep(c);
		f.t = t;
	}
}

void rt_ir_fresh_add_light(inout IRFresh f, vec3 x1, inout vec3 p_radiance, inout uint rng) {
	rt_ir_take_light(p_radiance);
	rt_ir_light_candidate(f, x1, rng);
}

// Step 3b-2: the sample's bounce as a hybrid candidate, where x2 is not reconnectable but may start a hybrid shift
// (rt_pt_x2_eval() recorded its density p2 and BSDF f2 for the bounce to x3) and the edge from x2 to the rough x3 (or
// the sky) is reconnectable. Its domain is x1's lobe numbers times the area at x3, so its contribution is
// F = f1 / p1 * G(x2, x3) * (E2 p2 + f2 L3) (E2: x2's own light, the path's estimate of it; L3: the light from x3) and
// the density it was drawn with p2 G (the trace keeps every such path past x2, without Russian roulette). Returns false
// where the sample is not hybrid (the caller adds it as a plain candidate).
bool rt_ir_fresh_add_hybrid(inout IRFresh f, vec3 x0, vec3 x1, vec3 p_dir1, vec3 x2, vec3 n2, bool p_x3_hit, vec3 x3, vec3 n3, vec3 p_dir2,
		vec3 E2, vec3 L3, uint p_seed, inout uint rng) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint b = rt_ir_record_base(pixel);
	float p1 = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 14u)]);
	float p2 = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 26u)]);
	vec3 f2 = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 27u)], rt_ir.data[rt_ir_phys(b + 28u)], rt_ir.data[rt_ir_phys(b + 29u)]));
	if (!(p1 > 0.0) || !(p2 > 0.0) || !rt_ir_edge_reconnectable(pixel, x0, x1, x2, n2, p_x3_hit, x3, n3)) {
		return false;
	}
	float g = 1.0;
	IRReservoir c = rt_ir_fresh_none();
	c.x1 = x1;
	c.dir = p_dir2;
	if (p_x3_hit) {
		vec3 d = x3 - x2;
		float d2 = dot(d, d);
		g = abs(dot(n3, p_dir2)) / d2;
		vec3 e = x3 - x1;
		c.dist = length(e);
		c.dir = e / c.dist;
	}
	IRSurface surf = rt_ir_surface(pixel);
	c.n1 = surf.N;
	c.n2 = p_x3_hit ? n3 : surf.N;
	c.L = L3;
	c.M = 1u;
	c.lobe_rng = rt_ir.data[rt_ir_phys(b + 25u)];
	c.hybrid = true;
	c.seed = p_seed;
	c.F = rt_ir_f(surf, p_dir1) / p1 * g * (E2 * p2 + f2 * L3);
	f.k++;
	float t = luminance(c.F);
	float w = t / (g * p2 * f.rate);
	if (!(w > 0.0) || isinf(w) || any(greaterThan(L3, vec3(60000.0)))) {
		return true;
	}
	f.w_sum += w;
	if (rand(rng) * f.w_sum < w) {
		rt_ir_fresh_keep(c);
		f.t = t;
	}
	return true;
}

#define RT_IR_NOWHERE ivec2(-1)
bool rt_ir_shift_hybrid(ivec2 p_pixel, IRReservoir r, out vec3 r_F, out vec3 r_dir, out float r_dist); // raygen

// Set by the temporal pass while it shifts last frame's reservoir (rt_ir_target_seen()).
bool rt_ir_probe_x2 = false;

// The target of r at the surface (x, n, ng) times whether that surface sees r's point (its luminance;
// r_vis the transmittance). Traces only when the target is positive.
// A hybrid sample is shifted by replaying it from p_at's camera hit (rt_ir_shift_hybrid()); r_vis is then the shifted
// contribution over the sample's own target. RT_IR_NOWHERE: the surface is the sample's own as seen now (last frame's
// surface in the temporal pass), where the shift is the identity.
// r_rgb: the sample's value there with that (rt_ir_shifted_rgb()).
float rt_ir_target_seen(IRReservoir r, vec3 x, IRSurface p_s, float p_eye_dist, inout uint rng, out vec3 r_dir, out float r_dist, out vec3 r_vis,
		ivec2 p_at, out vec3 r_rgb) {
	r_vis = vec3(0.0);
	r_rgb = vec3(0.0);
	if (!(r.W > 0.0)) {
		r_dir = r.dir;
		r_dist = 0.0;
		return 0.0;
	}
	if (r.hybrid) {
		float own = rt_ir_target(r, x, p_s, r_dir, r_dist);
		if (!(own > 0.0)) {
			return 0.0;
		}
		vec3 F = r.F;
		// Without hybrid shifts compiled (a hybrid sample kept from before the settings changed), the shift fails.
		if (p_at != RT_IR_NOWHERE && (!RT_IR_HYBRID_COMPILED || !rt_ir_shift_hybrid(p_at, r, F, r_dir, r_dist))) {
			return 0.0;
		}
		r_vis = min(F / own, vec3(65000.0));
		r_rgb = F;
		return luminance(F);
	}
	vec3 trgb = rt_ir_target_rgb(r, x, p_s, r_dir, r_dist);
	float t = luminance(trgb);
	if (!(t > 0.0)) {
		return 0.0;
	}
	if (r.dist < 0.0) {
		vec3 o = x + p_s.offset;
		rt_set_shadow_origins(o, o, p_s.Ng);
		r_vis = lights_shadow_transmittance(lights_get(uint(-r.dist) - 1u), o, r_dir, r_dist, p_s.shadow_mask, rng);
		r_rgb = trgb * r_vis;
		return t * luminance(r_vis);
	}
	vec3 o = offset_ray_origin(x, p_s.Ng, p_eye_dist);
	float reach = r.dist > 0.0 ? max(r_dist * 0.999 - 0.01, 0.001) : 10000.0;
	rt_shadow_clear_only = true;
	r_vis = lights_trace_shadow_ray(o, r_dir, reach, RT_BOUNCE_MASK, rng);
	rt_shadow_clear_only = false;
	// A reconnection is the straight segment x1 -> x2 (or to the sky): anything on it makes it another path, which the
	// trace follows through that surface's own BSDF (a translucent leaf's transmission). A shadow ray lets light
	// through translucent and backlit surfaces (coloured shadows, right for a light's sample), which here would count
	// the light behind a leaf twice: once through the leaf's transmission when a path hits it, once here (8 Dec:
	// wind-shader foliage with backlight, +60% on the floor under it). Only a clear segment passes.
	r_vis = vec3(min(r_vis.r, min(r_vis.g, r_vis.b)) >= 0.999 ? 1.0 : 0.0);
	if (rt_ir_probe_x2 && r.dist > 0.0 && max(r_vis.r, max(r_vis.g, r_vis.b)) > 0.0) {
		// Last frame's sample: its point x2 must still lie on a surface. The visibility ray stops short of x2, so a
		// point left in the air by moving geometry (a leaf in the wind) would pass and keep lighting this surface for
		// frames, while the surface now also lights it from where it is (the scene seen twice: brighter, 8 Dec). A
		// short ray across x2 must meet something; otherwise the shift fails (the path does not exist this frame).
		// ReSTIR BDPT (Hedstrom et al. 2025, section 2.4) moves the reconnection vertex with its geometry instead,
		// and Kajiya re-traces its reservoirs' rays and checks they hit about the same point.
		float e = 0.003 + 0.0005 * r_dist;
		rt_shadow_clear_only = true;
		vec3 probe = lights_trace_shadow_ray(o + r_dir * (r_dist - e), r_dir, 2.0 * e, RT_BOUNCE_MASK, rng);
		rt_shadow_clear_only = false;
		if (!(min(probe.r, min(probe.g, probe.b)) < 1.0)) {
			r_vis = vec3(0.0);
		}
	}
	r_rgb = trgb * r_vis;
	return t * luminance(r_vis);
}

// Resamples res[0] (the canonical reservoir, this surface's own) with count - 1 others for the surface
// (x1, N, Ng), by generalized RIS (Lin et al. 2022) with pairwise MIS (Bitterli 2022, chapter 9; as
// RTXDI's pairwise mode and ReSTIR PT): each other reservoir i is weighed against the canonical one alone,
// m_i(y) = M_i p_i(y) / (M_i p_i(y) + M_c p_c(y)) / k, and the canonical sample takes the rest of each
// pair, so the weights sum to one for any sample whichever reservoirs can produce it. The shift is a
// reconnection to the sample's point x2 (no Jacobian in area measure at x2), and its target includes
// whether the receiving surface sees x2: a neighbour's sample is traced to from here, and the canonical
// sample from each neighbour's surface. Nothing is dropped after resampling, so blocked samples no longer
// lose light. The canonical sample is taken as seen from here (it is this surface's own traced path or
// a sample already checked from here by the pass before).
// Returns the combined reservoir; r_vis: the transmittance to the sample chosen.
#define RT_IR_MAX_CANDIDATES (1u + RT_IR_NEIGHBOURS)
// p_paired: the transmittances are given, found by the pair pass or taken by the temporal shortcut (p_vis_here[i]: res[i]'s sample from here,
// p_vis_there[i]: the canonical sample from res[i]'s surface); otherwise they are traced here.
// p_any_shift: the others are last frame's reservoir for this same surface, so any canonical sample shifts to it;
// otherwise (spatial partners, the temporal fallback) only rough points, lights, the sky and hybrids do.
IRReservoir rt_ir_combine(IRReservoir res[RT_IR_MAX_CANDIDATES], IRSurface surf[RT_IR_MAX_CANDIDATES], uint count, vec3 x1, float p_eye_dist, bool p_paired, bool p_any_shift,
		vec3 p_vis_here[RT_IR_MAX_CANDIDATES], vec3 p_vis_there[RT_IR_MAX_CANDIDATES], inout uint rng, out vec3 r_vis, out vec3 r_shade) {
	IRReservoir c = res[0];
	uint k = count - 1u;
	float Mc = float(max(c.M, 1u));
	vec3 c_dir;
	float c_dist;
	vec3 N = surf[0].N;
	// The canonical sample's colour here, for its target and its shading (once); its target is kept from the pass
	// before where known (the same surface, the same sample).
	bool c_live = c.W > 0.0 && rt_ir_lit(c);
	vec3 c_rgb = c_live ? rt_ir_target_rgb(c, x1, surf[0], c_dir, c_dist) : vec3(0.0);
	float t_cc = !c_live ? 0.0 : (c.t >= 0.0 ? c.t : (c.dist < 0.0 ? luminance(c_rgb) * luminance(c.L) : luminance(c_rgb)));
	// Step 4, vector weights (ReSTIR PT Enhanced, section 6.3): the shading sums every candidate's value here times
	// its weight, sum m_i F(Y_i) W_i, the estimate with the choice of candidate marginalized out, so the colour of
	// every candidate is kept rather than the luminance-chosen one's.
	vec3 shade_sum = vec3(0.0);

	float w_sum = 0.0;
	uint m_sum = c.M;
	uint chosen = ~0u;
	float chosen_target = 0.0;
	vec3 chosen_dir = vec3(0.0);
	float chosen_dist = 0.0;
	vec3 chosen_vis = vec3(0.0);
	float canonical_mis = k == 0u ? 1.0 : 0.0;
	for (uint i = 1u; i < count; i++) {
		IRReservoir r = res[i];
		m_sum += r.M;
		float Mi = float(r.M);
		// The canonical sample at neighbour i's surface (seen from there), for the canonical's share of the pair.
		if (t_cc > 0.0) {
			vec3 d;
			float dd;
			vec3 v;
			float t_ic = 0.0;
			// Spatially only rough points and the sky reconnect, in both directions of a pair; last frame's
			// reservoir for the same surface takes any sample, so the canonical sample shifts to it too.
			if (p_any_shift || c.rough || c.dist <= 0.0 || c.hybrid) {
				if (p_paired) {
					t_ic = rt_ir_target(c, r.x1, surf[i], d, dd) * luminance(p_vis_there[i]);
				} else {
					vec3 rgb;
					t_ic = rt_ir_target_seen(c, r.x1, surf[i], p_eye_dist, rng, d, dd, v, RT_IR_NOWHERE, rgb);
				}
			}
			float den = Mc * t_cc + Mi * t_ic;
			canonical_mis += den > 0.0 ? Mc * t_cc / den / float(k) : 1.0 / float(k);
		}
		// Neighbour i's sample here.
		if (!(r.W > 0.0) || !rt_ir_lit(r)) {
			continue;
		}
		vec3 dir_q;
		float dist_q;
		vec3 vis_q;
		float t_ci;
		vec3 rgb_ci;
		if (p_paired) {
			vis_q = p_vis_here[i];
			vec3 trgb = rt_ir_target_rgb(r, x1, surf[0], dir_q, dist_q);
			t_ci = luminance(trgb) * luminance(vis_q);
			rgb_ci = rt_ir_shifted_rgb(r, trgb, vis_q);
		} else {
			t_ci = rt_ir_target_seen(r, x1, surf[0], p_eye_dist, rng, dir_q, dist_q, vis_q, ivec2(RT_LAUNCH_ID.xy), rgb_ci);
		}
		if (!(t_ci > 0.0)) {
			continue;
		}
		vec3 d;
		float dd;
		float t_ii = r.t >= 0.0 ? r.t : rt_ir_target_own(r, r.x1, surf[i], d, dd);
		float den = Mi * t_ii + Mc * t_ci;
		float m = den > 0.0 ? Mi * t_ii / den / float(k) : 0.0;
		float w = m * t_ci * r.W;
		w_sum += w;
		shade_sum += m * r.W * rgb_ci;
		if (w > 0.0 && rand(rng) * w_sum < w) {
			chosen = i;
			chosen_target = t_ci;
			chosen_dir = dir_q;
			chosen_dist = dist_q;
			chosen_vis = vis_q;
		}
	}
	if (t_cc > 0.0) {
		float w = canonical_mis * t_cc * c.W;
		w_sum += w;
		vec3 c_vis = c.dist < 0.0 ? c.L : (c.hybrid ? c.F / t_cc : vec3(1.0));
		shade_sum += canonical_mis * c.W * rt_ir_shifted_rgb(c, c_rgb, c_vis);
		if (w > 0.0 && rand(rng) * w_sum < w) {
			chosen = 0u;
			chosen_target = t_cc;
			chosen_dir = c_dir;
			chosen_dist = c_dist;
			chosen_vis = c.dist < 0.0 ? c.L : (c.hybrid ? c.F / t_cc : vec3(1.0));
		}
	}

	IRReservoir out_r = c;
	out_r.M = min(m_sum, RT_IR_M_CAP);
	out_r.W = 0.0;
	r_vis = vec3(0.0);
	if (chosen != ~0u && w_sum > 0.0 && chosen_target > 0.0) {
		IRReservoir s = res[chosen];
		// The stored sample keeps x2 and its light; x1 becomes this surface.
		out_r.L = s.L;
		out_r.n2 = s.n2;
		out_r.u = s.u;
		out_r.rough = s.rough;
		out_r.age = s.age;
		out_r.lobe_rng = s.lobe_rng;
		out_r.hybrid = s.hybrid;
		out_r.seed = s.seed;
		out_r.F = vec3(0.0);
		out_r.dir = chosen_dir;
		out_r.dist = s.dist > 0.0 ? chosen_dist : min(s.dist, 0.0);
		out_r.W = w_sum / chosen_target;
		// Its own target here (rt_ir_target_own()): a light sample's carries its transmittance, as chosen_target does;
		// a bounce's does not.
		out_r.t = s.dist < 0.0 ? chosen_target : chosen_target / max(luminance(chosen_vis), 1e-30);
		r_vis = chosen_vis;
		if (s.dist < 0.0) {
			// A light sample keeps its transmittance from here.
			out_r.L = chosen_vis;
			r_vis = vec3(1.0);
		} else if (s.hybrid) {
			// A hybrid sample keeps its contribution here (the shift's ratio times its own).
			out_r.F = chosen_vis * luminance(s.F);
			r_vis = vec3(1.0);
		}
	}
	out_r.x1 = x1;
	out_r.n1 = N;
	r_shade = shade_sum;
	return out_r;
}

IRReservoir rt_ir_empty(vec3 x1, vec3 N) {
	IRReservoir r;
	r.x1 = x1;
	r.n1 = N;
	r.dir = N;
	r.dist = 0.0;
	r.n2 = N;
	r.u = vec2(0.0);
	r.L = vec3(0.0);
	r.M = 0u;
	r.rough = false;
	r.W = 0.0;
	r.age = 0u;
	r.stagnancy = 0.0;
	r.lobe_rng = 0u;
	r.hybrid = false;
	r.F = vec3(0.0);
	r.seed = 0u;
	r.t = -1.0;
	return r;
}

// Trace pass, after the pixel's samples: this frame's initial reservoir (the samples' first
// bounces, one candidate drawn with the path's density) goes to this frame's slot, with what the
// reuse passes need to shade the pixel. p_share: the share of the pixel's samples that took the
// diffuse lobe (they are shaded from the reservoir), or -1 where no camera ray found a surface to
// reuse on.
// The initial reservoir from the candidates (rt_ir_fresh_keep() left the one chosen in the slot; one whose light the
// slot could not hold stays empty, as before).
void rt_ir_finish_initial(vec3 x1, IRFresh p_fresh) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint b = rt_ir_record_base(pixel);
	IRReservoir fresh = p_fresh.w_sum > 0.0 ? rt_ir_load(rt_ir_state() & 1u, pixel) : rt_ir_fresh_none();
	bool kept = fresh.W > 0.0;
	fresh.x1 = x1;
	fresh.n1 = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	fresh.M = 1u; // however many candidates built it (RTXDI)
	fresh.W = p_fresh.w_sum > 0.0 && kept ? p_fresh.w_sum / (float(p_fresh.k) * p_fresh.t) : 0.0;
	fresh.t = -1.0; // the candidates' x1 may differ from the pixel's (several samples); the temporal pass evaluates it
	rt_ir_store(rt_ir_state() & 1u, pixel, fresh);
}

// One sample a pixel (known when the variant is built): the trace leaves its sample in the record (rt_ir_defer())
// and the temporal pass makes the candidates from it (rt_ir_build_deferred()), the same values in the same order, so
// the trace's raygen carries none of the candidates' BSDF and target code (about 30 of its registers before
// scheduling and 60k instructions, RDNA3, 9 Dec). Record words: 30-32 x1, 33-35 the bounce's light L, 36 the
// variable rate's chance, 37 flags, 38 the direction, 39-42 x2 and its normal; a hybrid's x3 values stay in the
// temporal slot (rt_ir_hybrid_keep_x3()), with L3 over the radiance there.
#define RT_IR_DEFERRED (RT_GET_SAMPLE_MODE() == 0u)
#define RT_IR_DEFER_ACTIVE 1u
#define RT_IR_DEFER_TRACED 2u
#define RT_IR_DEFER_HAS_X2 4u
#define RT_IR_DEFER_ROUGH 8u
#define RT_IR_DEFER_HYBRID 16u // x3 seen: a hybrid candidate first
#define RT_IR_DEFER_X3_HIT 32u

void rt_ir_defer(uint p_flags, vec3 p_L, float p_rate) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	rt_ir.data[rt_ir_phys(b + 33u)] = floatBitsToUint(p_L.r);
	rt_ir.data[rt_ir_phys(b + 34u)] = floatBitsToUint(p_L.g);
	rt_ir.data[rt_ir_phys(b + 35u)] = floatBitsToUint(p_L.b);
	rt_ir.data[rt_ir_phys(b + 36u)] = floatBitsToUint(p_rate);
	rt_ir.data[rt_ir_phys(b + 37u)] = p_flags;
}

void rt_ir_defer_L3(vec3 p_L3) {
	uint b = rt_ir_base(RT_IR_TEMPORAL_SLOT, ivec2(RT_LAUNCH_ID.xy));
	rt_ir.data[rt_ir_phys(b + 6u)] = floatBitsToUint(p_L3.r);
	rt_ir.data[rt_ir_phys(b + 7u)] = floatBitsToUint(p_L3.g);
	rt_ir.data[rt_ir_phys(b + 8u)] = floatBitsToUint(p_L3.b);
}

void rt_camera_ray(uvec2 p_pixel, out vec3 r_origin, out vec3 r_direction, out vec3 r_ray_origin); // raygen

void rt_ir_build_deferred() {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint b = rt_ir_record_base(pixel);
	uint fl = rt_ir.data[rt_ir_phys(b + 37u)];
	if ((fl & RT_IR_DEFER_ACTIVE) == 0u) {
		return; // no diffuse sample: the trace stored the empty reservoir
	}
	uint frame = uint(get_rt_param(RT_PARAM_FRAME_INDEX));
	uint rng = init_rng(uvec2(pixel), frame, 104729u); // the trace's ir_rng
	IRFresh f = rt_ir_fresh_init();
	f.rate = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 36u)]);
	vec3 x1 = rt_ir_kept_x1();
	vec3 L = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(b + 33u)], rt_ir.data[rt_ir_phys(b + 34u)], rt_ir.data[rt_ir_phys(b + 35u)]));
	vec3 dir = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 38u)]);
	bool has_x2 = (fl & RT_IR_DEFER_HAS_X2) != 0u;
	vec3 x2 = vec3(0.0);
	vec3 n2 = vec3(0.0, 0.0, 1.0);
	if (has_x2) {
		rt_ir_kept_x2(x2, n2);
	}
	bool hybrid_added = false;
	if (RT_IR_HYBRID_COMPILED && (fl & RT_IR_DEFER_HYBRID) != 0u) {
		vec3 E2, x3, n3, dir2, L3, unused;
		rt_ir_hybrid_kept(E2, x3, n3, dir2, L3, unused);
		vec3 eye, eye_dir, eye_start;
		rt_camera_ray(uvec2(pixel), eye, eye_dir, eye_start);
		uint seed = pcg_hash(init_rng(uvec2(pixel), frame, 0u) ^ 0x2545f491u) | 1u; // the trace's ir_path_seed
		hybrid_added = rt_ir_fresh_add_hybrid(f, eye, x1, dir, x2, n2, (fl & RT_IR_DEFER_X3_HIT) != 0u, x3, n3, dir2, E2, L3, seed, rng);
	}
	if (!hybrid_added) {
		rt_ir_fresh_add(f, x1, (fl & RT_IR_DEFER_TRACED) != 0u, dir, has_x2, x2, n2, (fl & RT_IR_DEFER_ROUGH) != 0u, L, rng);
	}
	rt_ir_light_candidate(f, x1, rng);
	rt_ir_finish_initial(x1, f);
}

void rt_ir_write_initial(vec3 x1, vec3 V, float p_eye_dist, IRFresh p_fresh, float p_share) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint b = rt_ir_record_base(pixel);
	rt_ir.data[rt_ir_phys(b + 9u)] = floatBitsToUint(p_share);
	if (p_share < 0.0) {
		// No surface: an empty reservoir out at RT_IR_NO_SURFACE, so this slot holds nothing older for next frame's
		// history and neighbour selection reads the pixel's absence from the slot alone (rt_ir_select_score()).
		rt_ir_store(rt_ir_state() & 1u, pixel, rt_ir_empty(vec3(RT_IR_NO_SURFACE), vec3(0.0, 0.0, 1.0)));
		return;
	}
	rt_ir.data[rt_ir_phys(b + 7u)] = rt_ir_pack_dir(V);
	rt_ir.data[rt_ir_phys(b + 8u)] = floatBitsToUint(p_eye_dist);
	rt_ir_finish_initial(x1, p_fresh);
}

// Temporal pass (launched over the whole frame after the trace): the initial reservoir resampled with
// last frame's for the same surface, into the temporal slot. A pixel not shaded from the reservoirs
// this frame carries last frame's forward unchanged.
void rt_ir_select_store(ivec2 p_pixel);

void rt_ir_temporal_pass() {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	if (rt_ir_guiding()) {
		rt_ir_guide_fold(pixel);
	}
	if (rt_ir_selecting()) {
		rt_ir_select_store(pixel); // the trace wrote every pixel's surface; the pair pass reads the choice
	}
	uint state = rt_ir_state();
	uint b = rt_ir_record_base(pixel);
	float share = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 9u)]);
	if (share < 0.0) {
		IRReservoir none = rt_ir_empty(vec3(0.0), vec3(0.0, 0.0, 1.0));
		rt_ir_store(RT_IR_TEMPORAL_SLOT, pixel, none);
		return;
	}
	// One sample a pixel: this pixel's initial reservoir, from the sample the trace left (its flags are 0 otherwise).
	rt_ir_build_deferred();
	uint rng = init_rng(uvec2(pixel), uint(get_rt_param(RT_PARAM_FRAME_INDEX)), 130363u);
	IRReservoir fresh = rt_ir_load(state & 1u, pixel);
	vec3 x1 = fresh.x1;
	vec3 N = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 2u)]);
	vec2 d_xy = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 4u)]);
	vec2 d_z = unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 5u)]);
	vec3 prev_pos = x1 + vec3(d_xy, d_z.x);
	float eye_dist = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 8u)]);
	vec2 prev_px = rt_prev_pixel(pixel, rt_motion_vector(x1, prev_pos));
	bool history = (state & 2u) != 0u;

	IRReservoir prev;
	ivec2 prev_q = ivec2(floor(prev_px));
	bool dual = false;
	bool has_prev = history && rt_ir_load_prev(prev_q, prev_pos, N, eye_dist, prev);
	if (history && !has_prev && rt_ir_enhanced() && rt_prev_inside(prev_q)) {
		// Step 4, dual motion vectors (Zeng et al. 2021, as ReSTIR PT Enhanced section 6.4 uses them): where this surface
		// was not seen last frame, what covered it then (the surface last frame's pixel there held) moved on screen with
		// its own motion, and the surface beside it on screen last frame by the same offset is taken as this one's
		// history: x moved by the occluder's motion back. The occluder is taken as still (its motion from its point
		// alone); the history found must still pass the surface test (rt_ir_load_prev()).
		IRReservoir occ = rt_ir_load(1u - (state & 1u), prev_q);
		if (occ.M > 0u) {
			vec2 dual_px = rt_prev_pixel(pixel, rt_motion_vector(occ.x1, occ.x1));
			ivec2 dual_q = ivec2(floor(dual_px));
			if (dual_q != prev_q && rt_ir_load_prev(dual_q, prev_pos, N, eye_dist, prev)) {
				has_prev = true;
				prev_q = dual_q;
				dual = true;
			}
		}
	}
	bool fallback = false;
	if (history && !has_prev && rt_ir_temporal_fallback()) {
		// Temporal fallback (NVIDIA RTXDI 3.2, ReSTIR GI and DI temporal resampling): no history for this surface (a
		// disocclusion, the frame's edge), so last frame's reservoir at this very pixel, zero motion, without the
		// surface test; the surface that covered it then often saw the same light. Its position is permuted within
		// 4 x 4 blocks by one offset a frame, as RTXDI does, so disocclusions show no repeating pattern. Unlike
		// RTXDI's (which skips visibility), the combine traces both shifts as for any history (p_paired false), and
		// since the surface differs only samples that reconnect anywhere are taken (rough points, lights, the sky)
		// and only those shift the other way (p_any_shift false), as in spatial reuse: it stays unbiased.
		uint u = rt_ir_hash32(uint(get_rt_param(RT_PARAM_FRAME_INDEX)) + 0x3c6ef372u);
		ivec2 off = ivec2(int(u & 3u), int((u >> 2u) & 3u));
		// This pixel in last frame's pixels (itself unless the render size changed).
		ivec2 here = ivec2(floor(rt_prev_pixel(pixel, vec2(0.0))));
		ivec2 fq = ((here + off) ^ ivec2(3)) - off;
		if (rt_prev_inside(fq)) {
			IRReservoir f = rt_ir_load(1u - (state & 1u), fq);
			if (f.M > 0u && f.W > 0.0 && (f.rough || f.dist <= 0.0) && !f.hybrid) {
				prev = f;
				prev_q = fq;
				has_prev = true;
				fallback = true;
			}
		}
	}
	if (has_prev && prev.dist < 0.0) {
		// Lights are renumbered every frame (render_raytracing.cpp); a light gone takes its sample with it.
		uint old = uint(-prev.dist) - 1u;
		uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
		uint remap = RT_IR_HEADER + pixels * (RT_IR_SLOTS * RT_IR_STRIDE + RT_IR_RECORD + rt_ir_pair_vis_uints()) +
				uint(RT_IR_PAIR_SIZE * RT_IR_PAIR_SIZE) * RT_IR_PAIR_UINTS;
		uint now = old < min(rt_ir.data[rt_ir_phys(1)], RT_IR_REMAP) ? rt_ir.data[rt_ir_phys(remap + old)] : 0u;
		prev.dist = -float(now);
		if (now == 0u) {
			prev.W = 0.0;
		}
	}
	if (!(share > 0.0)) {
		rt_ir_store(RT_IR_TEMPORAL_SLOT, pixel, has_prev ? prev : rt_ir_empty(x1, N));
		return;
	}
	IRReservoir res[RT_IR_MAX_CANDIDATES];
	res[0] = fresh;
	uint count = 1u;
	if (has_prev) {
		prev.M = min(prev.M, rt_ir_enhanced() && (state & 32u) == 0u ? rt_ir_decorrelated_cap(prev_q, prev, rng) : RT_IR_M_CAP);
		if (fallback) {
			prev.M = min(prev.M, RT_IR_FALLBACK_M);
		}
		prev.age = min(prev.age + 1u, RT_IR_AGE_MAX); // a frame older
		res[count++] = prev;
	}
	// Last frame's surface is this one, seen as it is now (its material and view): the targets of both
	// reservoirs use this frame's record.
	IRSurface surf[RT_IR_MAX_CANDIDATES];
	surf[0] = rt_ir_surface(pixel);
	surf[1] = surf[0];
	surf[1].N = has_prev ? prev.n1 : surf[0].N;
	surf[1].Ng = surf[1].N;
	vec3 vis;
	vec3 vis_here[RT_IR_MAX_CANDIDATES];
	vec3 vis_there[RT_IR_MAX_CANDIDATES];
	vec3 shade;
	// Temporal visibility shortcut (rendering/pathtracing/indirect_reuse_temporal_visibility_shortcut, state bit 7): with
	// history found for this very surface, neither shift's ray is traced. Every stored sample was seen from its own x1
	// when it was chosen (a fresh path, or a shift whose ray was traced), and both surfaces are this one within the
	// surface test, so each sample's transmittance is taken as the one it carries: 1 for a bounce, the stored one for
	// a light. Scene motion between the frames (a moving occluder) can make it stale for a frame. RTXDI's ReSTIR GI
	// temporal pass traces no visibility at all, and its ReSTIR DI pass has the same optional shortcut
	// (enableVisibilityShortcut, for history tested at that pixel last frame). The fallback and dual motion vectors
	// (another surface) and hybrid samples (their shift replays a path) still trace.
	bool shortcut = rt_ir_temporal_visibility_shortcut() && has_prev && !fallback && !dual && !prev.hybrid && !fresh.hybrid;
	vis_here[1] = prev.dist < 0.0 ? prev.L : vec3(1.0);
	vis_there[1] = fresh.dist < 0.0 ? fresh.L : vec3(1.0);
	rt_ir_probe_x2 = true;
	IRReservoir t = count > 1u ? rt_ir_combine(res, surf, count, x1, eye_dist, shortcut, !fallback, vis_here, vis_there, rng, vis, shade) : fresh;
	rt_ir_probe_x2 = false;
	// Carries last frame's smoothed stagnancy to the spatial pass (-1: none, start from this frame's).
	t.stagnancy = has_prev ? prev.stagnancy : -1.0;
	rt_ir_store(RT_IR_TEMPORAL_SLOT, pixel, t);
}

// Paired spatial reuse (ReSTIR PT Enhanced, section 3). Each pairing table pairs every texel with one partner
// whose offset points back; tiled over the frame with a per-frame offset and flips (a symmetry of the tiling, so
// pairs stay pairs), each pixel gets RT_IR_NEIGHBOURS partners a frame. A pair's two shifts (each pixel's sample to
// the other's surface) are traced once, by the pair's first pixel, in a pass of their own (rt_ir_pair_pass()); the
// spatial pass then resamples with them.
uint rt_ir_pair_vis_base(ivec2 p_pixel) {
	uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
	return RT_IR_HEADER + pixels * (RT_IR_SLOTS * RT_IR_STRIDE + RT_IR_RECORD) + rt_reuse_index(p_pixel) * rt_ir_pair_vis_uints();
}

// p_pixel's partner in pairing table p_table this frame (may lie off the frame).
ivec2 rt_ir_partner(ivec2 p_pixel, uint p_table) {
	uint pixels = rt_reuse_grid().x * rt_reuse_grid().y;
	uint frame = uint(get_rt_param(RT_PARAM_FRAME_INDEX));
	uint f = p_table < 3u ? rt_ir_hash32(frame * 3u + p_table + 0x51ed27u) : rt_ir_hash32(frame * 8u + p_table + 0x2c1b3c6du);
	bool fx = (f & 0x10000u) != 0u;
	bool fy = (f & 0x20000u) != 0u;
	ivec2 q = ivec2(fx ? -p_pixel.x : p_pixel.x, fy ? -p_pixel.y : p_pixel.y) + ivec2(int(f & 0xFFu), int((f >> 8u) & 0xFFu));
	q = ((q % RT_IR_PAIR_SIZE) + RT_IR_PAIR_SIZE) % RT_IR_PAIR_SIZE;
	uint base = RT_IR_HEADER + pixels * (RT_IR_SLOTS * RT_IR_STRIDE + RT_IR_RECORD + rt_ir_pair_vis_uints());
	uint w = rt_ir.data[rt_ir_phys(base + uint(q.y * RT_IR_PAIR_SIZE + q.x) * RT_IR_PAIR_UINTS + (p_table >> 1u))] >> ((p_table & 1u) * 16u);
	ivec2 d = ivec2(int(w << 24u) >> 24, int(w << 16u) >> 24);
	return p_pixel + ivec2(fx ? -d.x : d.x, fy ? -d.y : d.y);
}

// Compatibility-guided neighbour selection (Junkins, Kettunen, Lin, Ramamoorthi and Wyman, HPG 2026, section 5),
// paired: each pixel scores its partner in every table by the paper's heuristic (eq. 14-15) and keeps
// RT_IR_NEIGHBOURS of them. A pair is traced when either pixel keeps it, so the pair pass still traces each shift
// once and a pixel whose partner did not keep it still has its transmittances. To keep those extra rays few, both
// pixels of a pair score it alike: the score is made symmetric (the falloff radius s from the nearer of the two hits)
// and the random key that ranks it is drawn from the pair, not the pixel. The tables are visited in one order a frame
// for every pixel and the first scoring 0.5 or more are kept at once, stopping when RT_IR_NEIGHBOURS are found (the
// paper's early stopping), so on open surfaces both pixels of a pair keep it and the rays are those of plain paired
// reuse. Where fewer are good, the rest are drawn in proportion to the score by weighted reservoir sampling without
// replacement (A-ES, Efraimidis and Spirakis, as the paper does), never the best alone, which would reuse the same
// partner frame after frame. Each score reads the partner's x1 and n1, four consecutive words of this frame's slot
// (one G-buffer tap, as the paper's pass). The choice reads the camera hits only, never the samples or their
// weights, so the resampling stays unbiased (Wyman et al. 2023, as the paper notes).
#define RT_IR_SELECT_OMEGA 0.05 // solid angle (sr) of the position falloff's radius at the hit distance
#define RT_IR_SELECT_BETA 8.0 // normal term exponent
#define RT_IR_SELECT_GOOD 0.5 // a score this high is kept at once
#define RT_IR_SELECT_MIN 1e-6 // below it a partner is as good as none
#define RT_IR_SELECT_WORD 16u // the choice's word in the pixel's pair transmittances

// The pair (p_pixel, q)'s score; p_eye: the camera's position, p_d: p_pixel's hit distance from it.
float rt_ir_select_score(vec3 x, vec3 n, vec3 p_eye, float p_d, ivec2 q) {
	if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(RT_LAUNCH_SIZE.xy)))) {
		return 0.0;
	}
	uint o = rt_ir_base(rt_ir_state() & 1u, q);
	uvec4 w = uvec4(rt_ir.data[rt_ir_phys(o)], rt_ir.data[rt_ir_phys(o + 1u)], rt_ir.data[rt_ir_phys(o + 2u)], rt_ir.data[rt_ir_phys(o + 3u)]);
	vec3 y = uintBitsToFloat(w.xyz);
	if (!(y.x < RT_IR_NO_SURFACE)) {
		return 0.0; // no surface to reuse on there (rt_ir_write_initial())
	}
	float s = max(sqrt(RT_IR_SELECT_OMEGA / PI) * min(p_d, distance(y, p_eye)), 1e-8);
	float hn = max(dot(n, rt_ir_unpack_dir(w.w)), 0.0);
	return exp(-distance(x, y) / s) * pow(hn, RT_IR_SELECT_BETA);
}

// The A-ES key of pair (a, b) in table p_table this frame for score p_score (the larger, the earlier drawn): log(u) /
// score, the log of Efraimidis and Spirakis' u^(1 / w), with u hashed from the pair so both pixels rank it alike.
float rt_ir_select_key(ivec2 a, ivec2 b, uint p_table, float p_score) {
	uint ia = uint(a.y) * RT_LAUNCH_SIZE.x + uint(a.x);
	uint ib = uint(b.y) * RT_LAUNCH_SIZE.x + uint(b.x);
	uint h = rt_ir_hash32(min(ia, ib) ^ rt_ir_hash32(max(ia, ib) + (uint(get_rt_param(RT_PARAM_FRAME_INDEX)) * RT_IR_PAIR_TABLES + p_table) * 0x9e3779b9u));
	float u = (float(h >> 8u) + 1.0) / 16777216.0;
	return log(u) / p_score;
}

// The tables p_pixel keeps this frame, as a mask. Runs in the temporal pass and reads other pixels' x1 from this
// frame's slot (rt_ir_state() & 1), which the trace wrote. No thread of the temporal pass writes that slot (it stores
// to RT_IR_TEMPORAL_SLOT; the spatial pass rewrites the slot in a later dispatch), and no reuse pass changes a pixel's
// x1 (every reservoir of a pixel keeps the pixel's own camera hit). A change that lets the temporal pass write this
// slot, or move x1, must move the selection to its own dispatch, or the reads race.
uint rt_ir_select(ivec2 p_pixel) {
	uint b = rt_ir_record_base(p_pixel);
	if (uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 9u)]) < 0.0) {
		return 0u;
	}
	uint o = rt_ir_base(rt_ir_state() & 1u, p_pixel);
	vec3 x = uintBitsToFloat(uvec3(rt_ir.data[rt_ir_phys(o)], rt_ir.data[rt_ir_phys(o + 1u)], rt_ir.data[rt_ir_phys(o + 2u)]));
	vec3 n = rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(o + 3u)]);
	float d = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 8u)]);
	vec3 eye = x + rt_ir_unpack_dir(rt_ir.data[rt_ir_phys(b + 7u)]) * d;
	// This frame's order of the tables (Fisher-Yates on one hash), the same for every pixel.
	uint order[RT_IR_PAIR_TABLES];
	for (uint k = 0u; k < RT_IR_PAIR_TABLES; k++) {
		order[k] = k;
	}
	uint h = rt_ir_hash32(uint(get_rt_param(RT_PARAM_FRAME_INDEX)) + 0x7f4a7c15u);
	for (uint k = RT_IR_PAIR_TABLES - 1u; k > 0u; k--) {
		uint j = h % (k + 1u);
		h = rt_ir_hash32(h);
		uint t = order[k];
		order[k] = order[j];
		order[j] = t;
	}
	float key[RT_IR_PAIR_TABLES];
	uint mask = 0u;
	uint kept = 0u;
	for (uint k = 0u; k < RT_IR_PAIR_TABLES && kept < RT_IR_NEIGHBOURS; k++) {
		uint t = order[k];
		ivec2 q = rt_ir_partner(p_pixel, t);
		float sc = rt_ir_select_score(x, n, eye, d, q);
		key[t] = sc > RT_IR_SELECT_MIN ? rt_ir_select_key(p_pixel, q, t, sc) : -1e30;
		if (sc >= RT_IR_SELECT_GOOD) {
			mask |= 1u << t;
			kept++;
		}
	}
	// Fewer than RT_IR_NEIGHBOURS good ones: every table was scored; draw the rest by their keys.
	while (kept < RT_IR_NEIGHBOURS) {
		float best = -1e30;
		uint pick = RT_IR_PAIR_TABLES;
		for (uint t = 0u; t < RT_IR_PAIR_TABLES; t++) {
			if ((mask & (1u << t)) == 0u && key[t] > best) {
				best = key[t];
				pick = t;
			}
		}
		if (pick == RT_IR_PAIR_TABLES) {
			break;
		}
		mask |= 1u << pick;
		kept++;
	}
	return mask;
}

void rt_ir_select_store(ivec2 p_pixel) {
	rt_ir.data[rt_ir_phys(rt_ir_pair_vis_base(p_pixel) + RT_IR_SELECT_WORD)] = rt_ir_select(p_pixel);
}

// The tables p_pixel resamples with this frame (without neighbour selection, the first RT_IR_NEIGHBOURS).
uint rt_ir_selected(ivec2 p_pixel) {
	return rt_ir_selecting() ? rt_ir.data[rt_ir_phys(rt_ir_pair_vis_base(p_pixel) + RT_IR_SELECT_WORD)] : (1u << RT_IR_NEIGHBOURS) - 1u;
}

// Adaptive neighbour count: RTXDI's spatial resampling takes more neighbours where a pixel's history is short
// (numDisocclusionBoostSamples while M < targetHistoryLength, RTXDI-Library DI/SpatialResampling.hlsli); here the other
// way round, as a cost cut: a pixel whose temporal reservoir holds RT_IR_SETTLED_M or more candidates keeps one of its
// tables, every other pixel all of them. The count reads only the reservoir's M (its history length), never a sample
// or its weight, and the pairwise MIS of rt_ir_combine() weighs the candidates a pixel has, so the reuse stays
// unbiased. A pair is traced when either pixel keeps it (rt_ir_pair_pass()).
#define RT_IR_SETTLED_M RT_IR_M_CAP
#define RT_IR_SETTLED_TABLES 2u

uint rt_ir_kept_tables(ivec2 p_pixel) {
	uint m = rt_ir_selected(p_pixel);
	if (!rt_ir_adaptive_neighbours() || m == 0u) {
		return m;
	}
	uint f = rt_ir.data[rt_ir_phys(rt_ir_base(RT_IR_TEMPORAL_SLOT, p_pixel) + 9u)];
	if ((f & 0xFFu) < RT_IR_SETTLED_M) {
		return m;
	}
	// Settled: the lowest RT_IR_SETTLED_TABLES tables kept.
	uint kept = 0u;
	for (uint i = 0u; i < RT_IR_SETTLED_TABLES && m != 0u; i++) {
		uint low = m & (~m + 1u);
		kept |= low;
		m &= ~low;
	}
	return kept;
}

// Whether pixels a and b reuse each other: both have a surface and a temporal reservoir, and each surface lies in
// the other's plane with a close normal (tested both ways, so both pixels of a pair agree).
bool rt_ir_pair_compatible(ivec2 a, IRReservoir r_a, float p_share_a, float p_eye_a, ivec2 b, out IRReservoir r_b) {
	if (any(lessThan(b, ivec2(0))) || any(greaterThanEqual(b, ivec2(RT_LAUNCH_SIZE.xy))) || a == b) {
		return false;
	}
	uint bb = rt_ir_record_base(b);
	float sb = uintBitsToFloat(rt_ir.data[rt_ir_phys(bb + 9u)]);
	if (p_share_a < 0.0 || sb < 0.0) {
		return false;
	}
	r_b = rt_ir_load(RT_IR_TEMPORAL_SLOT, b);
	float eb = uintBitsToFloat(rt_ir.data[rt_ir_phys(bb + 8u)]);
	return r_a.M > 0u && r_b.M > 0u && dot(r_a.n1, r_b.n1) >= RT_IR_NORMAL &&
			abs(dot(r_a.n1, r_b.x1 - r_a.x1)) <= RT_IR_PLANE * p_eye_a && abs(dot(r_b.n1, r_a.x1 - r_b.x1)) <= RT_IR_PLANE * eb;
}

// The transmittance from surface (x, its record's Ng) to r's sample, if r's sample may be reconnected to and its
// target there is positive; else 0.
vec3 rt_ir_shift_vis(IRReservoir r, ivec2 p_at, IRReservoir at, inout uint rng) {
	if (!(r.W > 0.0) || !rt_ir_lit(r) || !(r.rough || r.dist <= 0.0 || r.hybrid)) {
		return vec3(0.0);
	}
	uint b = rt_ir_record_base(p_at);
	float eye = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 8u)]);
	vec3 d;
	float dist;
	vec3 vis;
	vec3 rgb;
	rt_ir_target_seen(r, at.x1, rt_ir_surface(p_at), eye, rng, d, dist, vis, p_at, rgb);
	return vis;
}

void rt_ir_store_pair_vis(ivec2 p_pixel, uint p_table, vec3 v) {
	uint b = rt_ir_pair_vis_base(p_pixel) + 2u * p_table;
	rt_ir.data[rt_ir_phys(b)] = packHalf2x16(v.rg);
	rt_ir.data[rt_ir_phys(b + 1u)] = packHalf2x16(vec2(v.b, 0.0));
}

vec3 rt_ir_load_pair_vis(ivec2 p_pixel, uint p_table) {
	uint b = rt_ir_pair_vis_base(p_pixel) + 2u * p_table;
	return vec3(unpackHalf2x16(rt_ir.data[rt_ir_phys(b)]), unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 1u)]).x);
}

// Pair pass (after the temporal pass): the pair's first pixel traces both shifts and writes each pixel its own.
void rt_ir_pair_pass() {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	uint rng = init_rng(uvec2(pixel), uint(get_rt_param(RT_PARAM_FRAME_INDEX)), 334214u);
	uint me = uint(pixel.y) * RT_LAUNCH_SIZE.x + uint(pixel.x);
	bool selecting = rt_ir_selecting();
	bool masked = selecting || rt_ir_adaptive_neighbours();
	uint mine = rt_ir_kept_tables(pixel);
	uint todo = 0u; // the pairs this pixel traces
	// This pixel's reservoir and record, read once for every table.
	uint bp = rt_ir_record_base(pixel);
	float share = uintBitsToFloat(rt_ir.data[rt_ir_phys(bp + 9u)]);
	float eye = uintBitsToFloat(rt_ir.data[rt_ir_phys(bp + 8u)]);
	IRReservoir a = rt_ir_load(RT_IR_TEMPORAL_SLOT, pixel);
	for (uint j = 0u; j < (selecting ? RT_IR_PAIR_TABLES : RT_IR_NEIGHBOURS); j++) {
		ivec2 q = rt_ir_partner(pixel, j);
		if (masked && ((mine >> j) & 1u) == 0u) {
			bool inside = all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, ivec2(RT_LAUNCH_SIZE.xy)));
			if (!inside || ((rt_ir_kept_tables(q) >> j) & 1u) == 0u) {
				rt_ir_store_pair_vis(pixel, j, vec3(0.0));
				continue; // neither pixel resamples with this pair
			}
		}
		IRReservoir b;
		bool ok = rt_ir_pair_compatible(pixel, a, share, eye, q, b);
		if (!ok) {
			rt_ir_store_pair_vis(pixel, j, vec3(0.0));
			continue;
		}
		if (me > uint(q.y) * RT_LAUNCH_SIZE.x + uint(q.x)) {
			continue; // the partner traces this pair
		}
		todo |= 1u << j;
	}
	// The traces after the tests, the k-th pair a pixel traces in the k-th round, so a warp's lanes trace together. With
	// the trace inside the loop over tables a warp steps through every table any of its lanes traces, most lanes idle
	// in each; with eight tables and partners chosen per pixel that was most of the pass's cost (ReSTIR PT Enhanced,
	// section 6.2.2, compacts its replay pairs against the same warp divergence).
	while (todo != 0u) {
		uint j = uint(findLSB(todo));
		todo &= todo - 1u;
		ivec2 q = rt_ir_partner(pixel, j);
		IRReservoir b = rt_ir_load(RT_IR_TEMPORAL_SLOT, q);
		rt_ir_store_pair_vis(pixel, j, rt_ir_shift_vis(b, pixel, a, rng));
		rt_ir_store_pair_vis(q, j, rt_ir_shift_vis(a, q, b, rng));
	}
}

// The reused light into the traced colour. A value that is not finite is left out: a temporal denoiser such as Ray
// Reconstruction can spread one such pixel into a blotch over frames.
void rt_ir_add_shading(ivec2 p_pixel, vec3 p_add) {
	if (any(isnan(p_add)) || any(isinf(p_add))) {
		return;
	}
	vec4 c = imageLoad(image, p_pixel);
	imageStore(image, p_pixel, vec4(c.rgb + p_add, c.a));
}

// Spatial pass (after the pair pass): this pixel's temporal reservoir resampled with its partners' from this frame,
// stored as this frame's reservoir (next frame's history), and the diffuse lobe of the samples that took it shaded
// with the sample chosen, added to the trace's output.
void rt_ir_spatial_pass() {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	if (pixel == ivec2(0)) {
		// Next frame's variable rate counters (rt_ir_rate()); this frame's trace has read them as last frame's.
		uint next = (uint(get_rt_param(RT_PARAM_FRAME_INDEX)) + 1u) & 1u;
		rt_ir.data[rt_ir_phys(4u + 3u * next)] = 0u;
		rt_ir.data[rt_ir_phys(5u + 3u * next)] = 0u;
		rt_ir.data[rt_ir_phys(6u + 3u * next)] = 0u;
	}
	uint state = rt_ir_state();
	uint b = rt_ir_record_base(pixel);
	float share = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 9u)]);
	if (share < 0.0) {
		return;
	}
	IRReservoir self_r = rt_ir_load(RT_IR_TEMPORAL_SLOT, pixel);
	if (!(share > 0.0)) {
		rt_ir_store(state & 1u, pixel, self_r);
		return;
	}
	uint rng = init_rng(uvec2(pixel), uint(get_rt_param(RT_PARAM_FRAME_INDEX)), 611953u);
	vec2 w_rg = unpackHalf2x16(rt_ir.data[rt_ir_phys(b)]);
	vec3 weight = vec3(w_rg, unpackHalf2x16(rt_ir.data[rt_ir_phys(b + 1u)]).x); // the throughput before the surface's BSDF
	float eye_dist = uintBitsToFloat(rt_ir.data[rt_ir_phys(b + 8u)]);
	vec3 x1 = self_r.x1;

	IRReservoir res[RT_IR_MAX_CANDIDATES];
	IRSurface surf[RT_IR_MAX_CANDIDATES];
	surf[0] = rt_ir_surface(pixel);
	vec3 vis_here[RT_IR_MAX_CANDIDATES];
	vec3 vis_there[RT_IR_MAX_CANDIDATES];
	res[0] = self_r;
	vis_here[0] = vec3(1.0);
	vis_there[0] = vec3(1.0);
	uint count = 1u;
	// The kept tables only, one a round (see rt_ir_pair_pass()).
	uint left = rt_ir_kept_tables(pixel);
	while (left != 0u) {
		uint j = uint(findLSB(left));
		left &= left - 1u;
		ivec2 q = rt_ir_partner(pixel, j);
		IRReservoir r;
		if (count < RT_IR_MAX_CANDIDATES && rt_ir_pair_compatible(pixel, self_r, share, eye_dist, q, r)) {
			res[count] = r;
			surf[count] = rt_ir_surface(q);
			vis_here[count] = rt_ir_load_pair_vis(pixel, j);
			vis_there[count] = rt_ir_load_pair_vis(q, j);
			count++;
		}
	}
	vec3 vis;
	vec3 shade;
	IRReservoir out_r = rt_ir_combine(res, surf, count, x1, eye_dist, true, false, vis_here, vis_there, rng, vis, shade);
	float stagnancy_now = min(float(out_r.age) / RT_IR_STAGNANCY_AGE, 1.0);
	out_r.stagnancy = self_r.stagnancy < 0.0 ? stagnancy_now : mix(self_r.stagnancy, stagnancy_now, RT_IR_STAGNANCY_EMA);
	// With Ray Reconstruction, a stagnant pixel now and then shows its own sample, traced from here (the trace's
	// reservoir, which the store below replaces): read whole only when it is shown.
	bool own = false;
	IRReservoir initial;
	if ((RT_FLAGS & RT_FLAG_DLSS_RR_ENABLED) != 0u && uintBitsToFloat(rt_ir.data[rt_ir_phys(rt_ir_base(state & 1u, pixel) + 8u)]) > 0.0) {
		float p = clamp(4.0 * RT_IR_DECORRELATION * sqrt(out_r.stagnancy), 0.0, 1.0);
		if (rand(rng) < p) {
			initial = rt_ir_load(state & 1u, pixel);
			own = true;
		}
	}
	rt_ir_store(state & 1u, pixel, out_r);
	// Step 5: the kept direction teaches the cell's guide (a light sample's or a hybrid's is not a bounce's).
	if (rt_ir_guiding() && out_r.W > 0.0 && !out_r.hybrid && !(out_r.dist < 0.0) && surf[0].mat.roughness >= RT_IR_MIN_ROUGHNESS) {
		rt_ir_guide_splat(x1, surf[0].N, out_r.dir);
	}
	if (own) {
		out_r = initial;
		vis = vec3(1.0);
	}
	if (!own) {
		// Vector weights (rt_ir_combine()): every candidate's colour, not the chosen sample's alone.
		rt_ir_add_shading(pixel, share * weight * shade);
	} else if (out_r.W > 0.0) {
		vec3 dir = out_r.dir;
		vec3 result;
		if (out_r.hybrid) {
			result = weight * out_r.F * out_r.W;
		} else if (out_r.dist < 0.0) {
			float dist;
			result = weight * rt_ir_light(out_r, x1, surf[0], dir, dist) * out_r.L * out_r.W;
		} else {
			float geo = out_r.dist > 0.0 ? abs(dot(out_r.n2, dir)) / (out_r.dist * out_r.dist) : 1.0;
			result = weight * rt_ir_f(surf[0], dir) * geo * out_r.L * out_r.W * vis;
		}
		rt_ir_add_shading(pixel, share * result);
	}
}
#endif
