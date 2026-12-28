/**************************************************************************/

#pragma once

#include "water_foam_table.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_device.h"

// White water's structure, shared by the sea (PhysXWaterSurface3D) and rivers (PhysXRiver3D) so the two cannot drift
// apart: a sheet where fresh, draining into holes torn at three scales with strands along their borders, rafts and
// scum, bubble grain and a crisp, ragged outline (docs/ideas/water.md, crisp foam). Shader text for a shader's global
// scope; its uniforms are the noise's tables, set by water_foam_set_lattice() (the caller passes its own detail scale
// and crispness).
//   float cover = wf_structure(p, amount, footprint, streak_dir, stretch, detail_scale, crisp);
// p in world metres, amount 0..1 (how much foam is left), footprint the pixel's size on the water (m; 0 under the
// path tracer: full detail), drawn out along streak_dir by 1 + stretch.
// The Mobile renderer reads the same pattern from a table worked out once (water_foam_table.h): written out, it was a fifth
// of the sea's program there, and a phone's graphics processor reloads a program longer than its instruction cache.
inline constexpr const char *WATER_FOAM_SHARED_GLSL = R"(
// In a hit shader the pattern's loops stay loops: drivers inline every call and unroll short loops, so each place that
// reads the pattern paid for 81 copies of the noise (docs/ideas/pt-code-size.md). Rasterization unrolls them as before.
#if defined(RT)
#define WF_KEEP [[dont_unroll]]
#else
#define WF_KEEP
#endif

#if CURRENT_RENDERER == RENDERER_MOBILE && !defined(RT)
#define WF_TABLE_READ
#endif

// How many levels finer than the pixel wf_fbm() reads its table: at the pixel's own level the foam's holes and grain
// blur before they are a pixel wide.
#define WF_SHARP 2.0

// A level for wf_fbm() that always reads the whole table: for soft patches metres wide.
#define WF_TABLE 0.0

// wf_fbm()'s level where a pixel spans px cells. Add log2() of a scale where the cells are that much smaller.
float wf_lod(float px) {
	return log2(max(px, 1e-6) * 32.0) - WF_SHARP;
}

// A hash's values at whole cells, 256 x 256 of them, repeating (water_foam_lattice()): r at the cell, g and b at the
// two offsets wf_holes() reads, a at the cell taken modulo 32 (wf_fbm()). The foam's pattern asks for a few hundred of
// them a pixel: read, not worked out each time.
uniform sampler2D wf_lattice : filter_nearest, repeat_enable;

// wf_fbm() worked out over the 32 x 32 cells it repeats in, 32 texels a cell (water_foam_fbm()).
uniform sampler2D wf_fbm_table : filter_linear_mipmap, repeat_enable;

// The four corners of a cell: (x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1).
mediump vec4 wf_corners(vec2 i) {
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	ivec2 c = ivec2(i);
	return vec4(texelFetch(wf_lattice, c & ivec2(255), 0).r, texelFetch(wf_lattice, (c + ivec2(1, 0)) & ivec2(255), 0).r,
			texelFetch(wf_lattice, (c + ivec2(0, 1)) & ivec2(255), 0).r, texelFetch(wf_lattice, (c + ivec2(1, 1)) & ivec2(255), 0).r);
#else
	// Gathered and blended here, not filtered: the sampler's weights have 8 bits, steps the foam's relief would show up close.
	return textureGather(wf_lattice, (i + 1.0) / 256.0).wzxy;
#endif
}

// Past the split into cell and place inside it, 16 bits are enough (a two-thousandth of a cell), and a phone does twice as many.
mediump float wf_noise(vec2 p) {
	vec2 i = floor(p);
	mediump vec2 f = p - i;
	mediump vec2 u = f * f * (3.0 - 2.0 * f);
	mediump vec4 c = wf_corners(i);
	mediump vec2 m = mix(c.xz, c.yw, u.x);
	return mix(m.x, m.y, u.y);
}

// Turned 36.87 degrees (a 3-4-5 triangle): each octave on its own lattice, so their sum has no axis to line up on.
// Value noise on one lattice per octave lined every crisp threshold of it up with the world's axes, short bars
// across and along the surf like a barcode.
vec2 wf_rot(vec2 p) {
	return vec2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y);
}

// The noise of wf_noise() over the hash that repeats every 32 cells.
mediump float wf_noise32(vec2 p) {
	vec2 i = floor(p);
	mediump vec2 f = p - i;
	mediump vec2 u = f * f * (3.0 - 2.0 * f);
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	ivec2 c = ivec2(i);
	mediump vec4 n = vec4(texelFetch(wf_lattice, c & ivec2(255), 0).a, texelFetch(wf_lattice, (c + ivec2(1, 0)) & ivec2(255), 0).a,
			texelFetch(wf_lattice, (c + ivec2(0, 1)) & ivec2(255), 0).a, texelFetch(wf_lattice, (c + ivec2(1, 1)) & ivec2(255), 0).a);
#else
	mediump vec4 n = textureGather(wf_lattice, (i + 1.0) / 256.0, 3).wzxy;
#endif
	mediump vec2 m = mix(n.xz, n.yw, u.x);
	return mix(m.x, m.y, u.y);
}

// Three octaves. Each octave's turn and scale is a matrix of whole numbers (2.24 times at 27 degrees, 5.1 times at 79),
// so their sum repeats exactly every 32 cells and fits a table: one read for three gathers and their blends. lod is
// wf_lod() of the pixel's size in cells of p. Closer than a quarter of a texel a pixel the sum is worked out instead:
// there the table's straight lines between texels would show in the foam's relief and torn edges. Both are the same
// function.
mediump float wf_fbm(vec2 p, float lod) {
	if (lod >= -2.0 - WF_SHARP) {
		return textureLod(wf_fbm_table, p / 32.0, lod).r;
	}
	mediump float r = 0.5 * wf_noise32(p);
	r += 0.3 * wf_noise32(vec2(2.0 * p.x - p.y, p.x + 2.0 * p.y) + 7.1);
	r += 0.2 * wf_noise32(vec2(p.x - 5.0 * p.y, 5.0 * p.x + p.y) - 3.3);
	return r;
}

#ifdef WF_TABLE_READ
// The pattern at WF_LEVELS amounts, four to a layer and the fourth again the next one's first, so one read holds the two
// levels an amount lies between; over WF_TABLE_CELLS cells of q, with mip levels (water_foam_table.glsl).
uniform sampler2DArray wf_table : filter_linear_mipmap, repeat_enable;
#define WF_LEVELS 10.0
#define WF_TABLE_CELLS 15.36
#define WF_TABLE_TEXELS 1024.0

vec2 wf_hash2(vec2 v) {
	vec3 p3 = fract(vec3(v.xyx) * vec3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.xx + p3.yz) * p3.zy);
}

// Tiled without repeating (Heitz and Neyret 2018; Mikkelsen 2022, "Practical Real-Time Hex-Tiling"): hexagons, each from
// its own place of the table and mirrored its own way (not turned: the pattern is drawn out along the streaks), with
// narrow seams, as the torn sheet averaged over a wide one reads as fog.
float wf_structure(vec2 p, float amount, float footprint, vec2 p_streak, float p_stretch, float p_detail_scale, float p_crisp) {
	float a = clamp(amount, 0.0, 1.0);
	if (a <= 0.0) {
		return 0.0;
	}
	vec2 sd = dot(p_streak, p_streak) > 1e-6 ? normalize(p_streak) : vec2(1.0, 0.0);
	vec2 q0 = p * p_detail_scale;
	vec2 q = vec2(dot(q0, sd) / (1.0 + p_stretch), dot(q0, vec2(-sd.y, sd.x)));
	const float SIDE = 7.0;
	vec2 g = q / SIDE;
	vec2 sk = vec2(g.x - g.y * 0.57735027, g.y * 1.15470054);
	vec2 b = floor(sk);
	vec2 f = sk - b;
	float z = 1.0 - f.x - f.y;
	float up = step(z, 0.0);
	vec2 v[3] = { b + vec2(up), b + vec2(up, 1.0 - up), b + vec2(1.0 - up, up) };
	vec3 w = up > 0.0 ? vec3(-z, 1.0 - f.y, 1.0 - f.x) : vec3(z, f.y, f.x);
	w = w * w * w;
	w = w * w * w * w;
	w /= w.x + w.y + w.z;
	float level = sqrt(a) * (WF_LEVELS - 1.0);
	float layer = min(floor(level / 3.0), 2.0);
	vec4 m = clamp(1.0 - abs(level - layer * 3.0 - vec4(0.0, 1.0, 2.0, 3.0)), 0.0, 1.0);
	float lod = max(log2(max(footprint * p_detail_scale, 1e-6) * WF_TABLE_TEXELS / WF_TABLE_CELLS) - 1.0, 0.0);
	vec4 s = vec4(0.0);
	for (int i = 0; i < 3; i++) {
		vec2 h = wf_hash2(v[i]);
		vec2 at = (q - vec2(v[i].x + 0.5 * v[i].y, v[i].y * 0.8660254) * SIDE) * (step(0.5, fract(h * 37.0)) * 2.0 - 1.0);
		s += w[i] * textureLod(wf_table, vec3(at / WF_TABLE_CELLS + h, layer), lod);
	}
	return dot(s, m);
}
#else
// Holes torn in a foam sheet, one per feature of a jittered grid (Worley 1996), each its own size: the cover left
// (1 where no hole), the nearest and second-nearest feature distances (for the strands along cell borders), in
// cell units, and how far inside a hole the point lies (0 at its edge, 1 at its middle). Every feature in the 3x3 neighbourhood carves its own hole, so a hole wider than its cell runs
// on into the next one instead of being cut along the straight cell border (a nearest-cell-only radius would).
// jit is the ragged tear added to the distance. Each layer tears at its own scale: the cell space is warped by noise a
// few times finer than the cells (film rupture stretched by the surface's strain, so the walls between holes bend and
// no border stays a straight segment), and each hole's edge wanders in lobes in proportion to its size.
mediump vec4 wf_holes(vec2 p, float open, float scale, float bias, float soft, float jit, float lod) {
	p += 0.22 * (vec2(wf_fbm(p * 2.3 + 1.3, lod + log2(2.3)), wf_fbm(p * 2.3 - 4.1, lod + log2(2.3))) - 0.5);
	mediump float lobe = wf_fbm(p * 3.7 + 7.3, lod + log2(3.7)) - 0.5;
	mediump float tear = wf_fbm(p * 9.1 - 2.6, lod + log2(9.1)) - 0.5;
	vec2 i = floor(p);
	mediump vec2 f = p - i;
	mediump float d1 = 8.0;
	mediump float d2 = 8.0;
	mediump float keep = 1.0;
	mediump float inside = 0.0;
	WF_KEEP for (int y = -1; y <= 1; y++) {
		WF_KEEP for (int x = -1; x <= 1; x++) {
			mediump vec2 g = vec2(float(x), float(y));
			mediump vec3 rnd = texelFetch(wf_lattice, ivec2(i + g) & ivec2(255), 0).rgb;
			mediump vec2 o = rnd.rg;
			// Each feature anywhere in its cell: kept near the middle (0.15 to 0.85) the cells stayed nearly a square
			// grid, and the strands along their borders ran as rows of short bars across and along the foam.
			mediump vec2 r = g + o - f;
			mediump float d = length(r);
			if (d < d1) {
				d2 = d1;
				d1 = d;
			} else if (d < d2) {
				d2 = d;
			}
			// No feature outside the 3x3 neighbourhood is nearer than one cell, and a hole reaches its radius
			// plus the tear and lobes (up to 0.16 + 0.43 of the radius) past it: at most 0.56 cells keeps every
			// hole whole (a larger one was cut along a straight line where the search ended).
			mediump float rad = min(open * max(rnd.b * scale - bias, 0.0), 0.56);
			if (rad > 0.0) {
				mediump float de = d + jit + rad * (0.6 * lobe + 0.25 * tear);
				keep = min(keep, smoothstep(rad - soft, rad + soft, de));
				inside = max(inside, (rad - de) / rad);
			}
		}
	}
	return vec4(keep, d1, d2, inside);
}

// How much of the surface foam covers, from its amount (docs/ideas/water.md "Ocean detail"). Fresh foam is a
// solid sheet. As it drains, films rupture: holes open, each its own size (some cells hold, some open wide),
// and grow until only torn strands of the borders between them are left (Plateau borders: Weaire and Hutzler
// 1999), drawn out a little along the wind's surface drift: the marbled lace an old whitecap leaves. Holes at
// three scales (about 2, 0.7 and 0.2 m) with ragged edges; clumps of bubbles (centimetres to a decimetre) give
// the sheet its grain. Each layer fades to its mean cover where it is finer than the pixel (footprint, m).
float wf_structure(vec2 p, float amount, float footprint, vec2 p_streak, float p_stretch, float p_detail_scale, float p_crisp) {
	vec2 sd = dot(p_streak, p_streak) > 1e-6 ? normalize(p_streak) : vec2(1.0, 0.0);
	vec2 q0 = p * p_detail_scale;
	// Drawn out along the drift by 1 + p_stretch.
	vec2 q = vec2(dot(q0, sd) / (1.0 + p_stretch), dot(q0, vec2(-sd.y, sd.x)));
	float lod = wf_lod(footprint * p_detail_scale); // in cells of q
	float lod_p = wf_lod(footprint); // and of p
	float a = clamp(amount, 0.0, 1.0);
	// No foam: the density is zero, and so is its crisp step while the step is narrower than its lowest threshold (0.07).
	if (a <= 0.02 && (p_crisp <= 0.0 || footprint * p_detail_scale < 0.02)) {
		return 0.0;
	}
	// Thin foam is translucent, thick foam opaque.
	float density = smoothstep(0.02, 0.35, a);
	if (p_crisp > 0.0) {
		// Crisp: a patch's edge is a narrow step of its density against a ragged threshold (fine noise), not
		// the soft blob of the amount texture; the thin haze an old patch leaves stays, translucent, so no foam
		// is lost.
		float rough = 0.6 * wf_fbm(q * 3.1 + 5.3, lod + log2(3.1)) + 0.4 * wf_fbm(q * 11.0 - 2.1, lod + log2(11.0));
		float t_edge = 0.32 + 0.5 * (rough - 0.5);
		float w_edge = clamp(0.02 + footprint * p_detail_scale * 2.0, 0.02, 0.3);
		// A thin patch's step rises only part way: a small, thin whitecap stays translucent with a soft rim, not a
		// paper-white chip (only a thick sheet reads as opaque).
		float outline = max(smoothstep(t_edge - w_edge, t_edge + w_edge, density) * mix(0.55, 1.0, smoothstep(0.35, 0.7, a)), 0.8 * density);
		density = mix(density, outline, p_crisp);
	}
	// Foam too thin to pass its threshold ends here (old whitecaps fade for a long time). Below too, work is
	// skipped only where its result is multiplied by zero, so no pixel changes.
	if (density <= 0.0) {
		return 0.0;
	}
	vec2 warp = vec2(wf_noise(q * 0.9 + 3.7), wf_noise(q * 0.9 - 8.1)) - 0.5;
	float open = 1.0 - pow(a, 0.6); // how far the foam has drained
	// Older foam has been sheared and drawn out longer by the surface currents: a stronger warp.
	float age_warp = 1.0 + 1.2 * open;
	// Ragged, torn edges: the distances jittered by finer noise.
	float rag = wf_fbm(q * 9.0, lod + log2(9.0)) - 0.5;
	float soft1 = 0.015 + footprint * p_detail_scale * 1.0;
	float soft2 = 0.015 + footprint * p_detail_scale * 2.8;
	float soft3 = 0.02 + footprint * p_detail_scale * 9.2;
	// Hole radius per cell: about a fifth of the cells hold, the rest open to sizes spread wide; each layer's holes
	// torn at its own scale (wf_holes).
	vec4 h1 = wf_holes(q * 0.5 + warp * 0.8 * age_warp, open, 1.5, 0.3, soft1, 0.22 * rag, lod + log2(0.5));
	// Each layer's cells turned against the last, so no two share an axis.
	vec4 h2 = wf_holes(wf_rot(q) * 1.4 + warp * 1.4 * age_warp + 11.0, open, 1.4, 0.25, soft2, 0.28 * rag, lod + log2(1.4));
	// The smallest holes open in clusters (a metre or two across) with stretches of unbroken sheet between: films
	// drain unevenly, and one even sprinkle of them read as a pocked stipple over all the near foam.
	float cluster3 = smoothstep(0.38, 0.68, wf_fbm(q * 0.6 + vec2(-9.3, 4.4), lod + log2(0.6)));
	vec4 h3 = wf_holes(wf_rot(wf_rot(q)) * 4.6 + warp * 2.0 * age_warp - 5.0, open * mix(0.25, 1.35, cluster3), 1.2, 0.15, soft3, 0.32 * rag, lod + log2(4.6));
	float keep1 = h1.x;
	float keep2 = h2.x;
	float keep3 = h3.x;
	float cover = keep1 * keep2 * mix(1.0, keep3, 0.75);
	// Torn strands along the larger cells' borders, breaking along their length.
	float strands = 0.0;
	if (a > 0.15) {
		float brk = smoothstep(0.4, 0.62, wf_fbm(q * 2.7 + 1.7, lod + log2(2.7)));
		float w = (0.04 + 0.07 * a) * brk;
		strands = max(1.0 - smoothstep(w - soft1, w + soft1, h1.z - h1.y + 0.2 * rag), 1.0 - smoothstep(w - soft2, w + soft2, h2.z - h2.y + 0.25 * rag));
	}
	// Only where the sheet still holds enough foam (thin foam leaves no web over open water).
	cover = max(cover, strands * smoothstep(0.15, 0.45, a));
	// Islands and bridges: rafts of film that have not ruptured yet, left in the holes (fade where under a pixel).
	// Only well inside the larger holes, so they float free of the hole's rim (no hairline gap round a raft).
	// Gone well before a raft is a pixel or two across (single-pixel specks in the open water otherwise).
	float raft = smoothstep(0.2, 0.5, a) * smoothstep(0.35, 0.5, max(h1.w, h2.w)) * (1.0 - clamp(footprint * p_detail_scale * 20.0 - 0.2, 0.0, 1.0));
	if (raft > 0.0) {
		cover = max(cover, raft * smoothstep(0.62, 0.68, wf_fbm(q * 6.3 + 3.1, lod + log2(6.3))));
	}
	// Thin scum of loose bubbles left in the holes.
	if (a > 0.05) {
		cover = max(cover, 0.22 * smoothstep(0.05, 0.4, a) * smoothstep(0.35, 0.75, wf_fbm(q * 5.3 - 4.1, lod + log2(5.3))));
	}
	// Past where the holes are under a pixel, their mean cover: the largest holes (about a metre and a half) stay
	// a few pixels across out to a few hundred metres, so only there (fading from a quarter of a cell a pixel; it
	// began at a fortieth, which smoothed the surf's bores 30 m away into even white bands).
	float coarse = clamp(footprint * p_detail_scale * 1.2 - 0.25, 0.0, 1.0);
	cover = mix(cover, clamp(1.0 - 1.4 * open * open, 0.05, 1.0), coarse);
	// Bubble clumps (about 7 cm cells, each its own brightness) and their walls (finer), to a few cm a pixel;
	// clusters of clumps (about 25 cm) carry on further out.
	float grain = 1.0 - clamp((footprint - 0.015) / 0.04, 0.0, 1.0);
	float cluster = 1.0 - clamp((footprint - 0.04) / 0.12, 0.0, 1.0);
	// Smooth, warped noise rather than cells, so the grain has no tile edges: soft clumps, the dark gaps
	// between them, and the small bright domes of single large bubbles.
	vec2 pw = p + 0.08 * warp;
	// Past a pixel each fades to its own mean (wf_fbm averages 0.5: clumps 0.62 + 0.45 * 0.5, gaps and domes rare),
	// not to 1: fading to 1 drew far foam about a fifth brighter than the same foam near, or under the path tracer
	// (no derivatives, full detail, the same mean), so distant patches read as flat white sheets.
	float bubbles = 0.84;
	if (grain > 0.0) {
		// The grain varies over the sheet (patches of fine, even froth beside coarse, pocked foam and smooth slick
		// films, about a metre across), not one even stipple of dots over all of it: real swash foam is patchy.
		float grain_patch = wf_fbm(p * 0.9 + vec2(13.1, -7.7), lod_p + log2(0.9));
		float coarse_grain = smoothstep(0.35, 0.7, grain_patch);
		// Two fixed scales blended, not one scale that varies (its rate times the distance from the origin sheared it).
		float clumps = mix(wf_fbm(pw * 20.0 + 4.7, lod_p + log2(20.0)), wf_fbm(pw * 11.0 - 6.2, lod_p + log2(11.0)), coarse_grain);
		// The dark gaps between clumps only in the coarse patches: sprinkled over the whole sheet they read as an even pocked
		// stipple from a few metres.
		float gaps = smoothstep(0.3, 0.12, mix(wf_fbm(pw * 36.0 - 2.9, lod_p + log2(36.0)), wf_fbm(pw * 22.0 + 8.4, lod_p + log2(22.0)), coarse_grain)) * smoothstep(0.5, 0.8, grain_patch);
		float domes = smoothstep(0.8, 0.95, wf_fbm(pw * 38.0 + 9.3, lod_p + log2(38.0))) * smoothstep(0.45, 0.8, grain_patch);
		bubbles = mix(0.84, (0.62 + 0.45 * clumps) * (1.0 - 0.3 * gaps) + 0.12 * domes, grain);
	}
	float mottle = 0.925;
	float thick = 0.93;
	if (cluster > 0.0) {
		mottle = mix(0.925, 0.7 + 0.45 * wf_fbm(pw * 3.5 + 2.3, lod_p + log2(3.5)), cluster);
		// Thicker and thinner stretches of the sheet (half a metre to a couple of metres): a fresh sheet is mottled, its
		// thin places greyer, not one even white.
		thick = mix(0.93, 0.78 + 0.3 * wf_fbm(pw * 1.1 - 7.7, lod_p + log2(1.1)), cluster);
	}
	bubbles *= mottle * thick;
	bubbles = mix(1.0, bubbles, 1.0 - 0.55 * max(p_crisp, 0.0));
	return clamp(cover * density * bubbles, 0.0, 1.0);
}
#endif // WF_TABLE_READ

// The bubbles' domes (the clumps' smooth height, as wf_structure's grain), their slope for the light to catch the
// foam's grain; none past a few centimetres a pixel.
vec2 wf_bubble_slope(vec2 p, float footprint) {
	float grain = 1.0 - clamp((footprint - 0.015) / 0.04, 0.0, 1.0);
	if (grain <= 0.0) {
		return vec2(0.0);
	}
	const float e = 0.01;
	float lod = wf_lod(footprint * 16.0);
	float h0 = wf_fbm(p * 16.0 + 4.7, lod);
	float hx = wf_fbm((p + vec2(e, 0.0)) * 16.0 + 4.7, lod);
	float hz = wf_fbm((p + vec2(0.0, e)) * 16.0 + 4.7, lod);
	return vec2(hx - h0, hz - h0) / e * 0.03 * grain;
}

// The noise two water surfaces cross-fade with in the path tracer, which has no blending: one keeps the water
// where it is above the blend weight, the other where it is below (stochastic transparency, Enderton et al. 2010),
// over 2 mm cells of the water, so a pixel's jittered samples average into the blend. A PCG hash (Jarzynski and
// Olano 2020): exact on large world coordinates, where sin() hashes repeat.
float water_fade_noise(vec2 world_xz) {
	uvec2 c = uvec2(ivec2(floor(world_xz * 500.0)));
	uint h = c.x * 747796405u + c.y * 2891336453u + 2654435769u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	h = (h >> 22u) ^ h;
	return float(h) / 4294967295.0;
}
)";

// The foam's hash of a cell, as its tables hold it.
inline uint8_t water_foam_hash(float p_x, float p_y) {
	const auto fract = [](float p_v) { return p_v - Math::floor(p_v); };
	float a = fract(p_x * 0.1031f);
	float b = fract(p_y * 0.1031f);
	float c = a;
	const float d = a * (b + 33.33f) + b * (c + 33.33f) + c * (a + 33.33f);
	a += d;
	b += d;
	c += d;
	return uint8_t(fract((a + b) * c) * 255.0f + 0.5f);
}

// The table wf_lattice reads: the same hash the shader had, at 256 x 256 whole cells. The pattern is the one it was
// over cells 0 to 255 and repeats from there, below 0 too, for each octave (no two octaves share a size or an angle, so
// their sum doesn't).
inline Ref<Texture2D> water_foam_lattice() {
	// Held by the shaders that read it: freed with the last of them.
	static ObjectID cached;
	const Ref<Texture2D> alive(ObjectDB::get_instance<Texture2D>(cached));
	if (alive.is_valid()) {
		return alive;
	}
	constexpr int SIZE = 256;
	Vector<uint8_t> data;
	data.resize(SIZE * SIZE * 4);
	uint8_t *w = data.ptrw();
	for (int y = 0; y < SIZE; y++) {
		for (int x = 0; x < SIZE; x++) {
			*w++ = water_foam_hash(x, y);
			*w++ = water_foam_hash(x + 17.3f, y + 5.1f);
			*w++ = water_foam_hash(x + 41.7f, y + 23.9f);
			*w++ = water_foam_hash(x % 32, y % 32);
		}
	}
	const Ref<Texture2D> texture = ImageTexture::create_from_image(Image::create_from_data(SIZE, SIZE, false, Image::FORMAT_RGBA8, data));
	cached = texture->get_instance_id();
	return texture;
}

// The table wf_fbm() reads: the same sum of the same hash, 32 cells of 32 texels a side, in half floats (the foam's
// relief is this pattern's slope, and 8 bits step it).
inline Ref<Texture2D> water_foam_fbm() {
	static ObjectID cached;
	const Ref<Texture2D> alive(ObjectDB::get_instance<Texture2D>(cached));
	if (alive.is_valid()) {
		return alive;
	}
	static constexpr int CELLS = 32;
	static constexpr int SIZE = CELLS * 32;
	struct Bake {
		float hash[CELLS][CELLS];
		uint16_t *out;

		float at(int p_x, int p_y) const { return hash[p_y & (CELLS - 1)][p_x & (CELLS - 1)]; }
		float noise(float p_x, float p_y) const {
			const float fx = p_x - Math::floor(p_x);
			const float fy = p_y - Math::floor(p_y);
			const float ux = fx * fx * (3.0f - 2.0f * fx);
			const int x = int(Math::floor(p_x));
			const int y = int(Math::floor(p_y));
			return Math::lerp(Math::lerp(at(x, y), at(x + 1, y), ux), Math::lerp(at(x, y + 1), at(x + 1, y + 1), ux), fy * fy * (3.0f - 2.0f * fy));
		}
		static void row(void *p_bake, uint32_t p_row) {
			const Bake &b = *static_cast<const Bake *>(p_bake);
			const float y = (p_row + 0.5f) * CELLS / SIZE;
			for (int i = 0; i < SIZE; i++) {
				const float x = (i + 0.5f) * CELLS / SIZE;
				const float sum = 0.5f * b.noise(x, y) + 0.3f * b.noise(2.0f * x - y + 7.1f, x + 2.0f * y + 7.1f) + 0.2f * b.noise(x - 5.0f * y - 3.3f, 5.0f * x + y - 3.3f);
				b.out[p_row * SIZE + i] = Math::make_half_float(sum);
			}
		}
	};
	Vector<uint8_t> data;
	data.resize(SIZE * SIZE * sizeof(uint16_t));
	Bake bake;
	bake.out = reinterpret_cast<uint16_t *>(data.ptrw());
	for (int y = 0; y < CELLS; y++) {
		for (int x = 0; x < CELLS; x++) {
			bake.hash[y][x] = water_foam_hash(x, y) / 255.0f;
		}
	}
	const WorkerThreadPool::GroupID rows = WorkerThreadPool::get_singleton()->add_native_group_task(&Bake::row, &bake, SIZE, -1, true, "Foam pattern");
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(rows);
	const Ref<Image> image = Image::create_from_data(SIZE, SIZE, false, Image::FORMAT_RH, data);
	image->generate_mipmaps();
	const Ref<Texture2D> texture = ImageTexture::create_from_image(image);
	cached = texture->get_instance_id();
	return texture;
}

// Every shader with WATER_FOAM_SHARED_GLSL in it needs its tables (the shared water shaders get them on their own).
inline void water_foam_set_lattice(const Ref<Shader> &p_shader) {
	if (p_shader->get_code().contains("sampler2D wf_lattice")) {
		p_shader->set_default_texture_parameter("wf_lattice", water_foam_lattice());
		p_shader->set_default_texture_parameter("wf_fbm_table", water_foam_fbm());
		if (RD::get_singleton() != nullptr && OS::get_singleton()->get_current_rendering_method() == "mobile") {
			p_shader->set_default_texture_parameter("wf_table", water_foam_table());
		}
	}
}
