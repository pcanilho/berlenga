#[compute]

#version 450

#VERSION_DEFINES

// Content-adaptive variable rate shading (docs/ideas/adaptive-vrs.md): NVIDIA Adaptive Shading's estimator (Yang,
// Zhdan, Kilgariff, Lum, Zhang, Johnson, Kim: "Visually Lossless Content and Motion Adaptive Shading in Games", 2019),
// as World of Warcraft (2024) and Unreal's contrast adaptive shading ship it: the error of shading a tile at half rate
// along x or y, estimated from the previous frame's final image, against a Weber-law just-noticeable difference.
//
// MODE_ANALYSE runs at the end of frame N on the tonemapped image: one workgroup per rate tile, E_x, E_y and the mean
// linear luma of the tile's internal (render resolution) pixels. MODE_RATE runs in frame N+1 after the depth prepass:
// one thread per tile, its depth reprojected into frame N with the camera matrices, writes the shading rate image.
// MODE_MOVE runs before MODE_RATE where frame N+1 has no depth yet (a tiler without a prepass) and the camera moved:
// frame N's tiles are carried forward by frame N's own depth (MODE_KEEP, at the end of frame N, five points a tile), each
// into the four tiles around where it lands, the finest rate winning (the scatter with an atomic of FSR 2's "Reconstruct
// previous depth", which carries depth the same way).
//
// A coarse tile can't be measured by its own picture: pixels inside a fragment are equal and the textures' mips a level or
// two blurrier, so detail that needs full rate reads as smooth and the tile would stay coarse for good. So MODE_RATE writes
// down the error each tile was judged by (tile_carried) and MODE_ANALYSE keeps it while the tile is coarse, unless even the
// coarse picture shows more. One coarse tile in REFRESH_PERIOD takes a turn at full rate and is measured afresh.
//
// Under a moving camera the rate follows the worst error at a tile's samples, but only one point's error is carried on: the
// worst of the worst, frame after frame, would spread over the screen a tile a frame. The point is another one every frame
// (stochastic filtering, Pharr et al. 2024, by the R2 sequence, Roberts 2018), the same in every tile, so the errors move
// as a whole and on average as fast as the camera; a fixed centre would hold still below half a tile a frame.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef MODE_ANALYSE

// The largest rate tile the analysis handles (VK_KHR_fragment_shading_rate texels are at most 32 x 32 in practice).
#define MAX_TILE 32

layout(set = 0, binding = 0) uniform sampler2D source_image;
layout(rgba16f, set = 0, binding = 1) uniform restrict writeonly image2D tile_stats; // xy: E / (mean luma + l), z: mean luma, w: 1
layout(set = 0, binding = 2) uniform sampler2D tile_carried; // MODE_RATE's, of this frame

#define FLAG_DECODE_SRGB 1u // The source holds sRGB-encoded colour (the tonemapper's output for an SDR target).
#define FLAG_CARRIED 2u // MODE_RATE ran this frame.

layout(push_constant, std430) uniform Params {
	ivec2 render_size; // The part of the internal-size buffers drawn this frame, at the origin (dynamic resolution).
	ivec2 tile_size; // The rate image's texel, in internal pixels.
	vec2 source_scale; // Source pixels per rendered pixel (an upscaled output is measured at the rendered pixels' stride).
	uint flags;
	float environment_luminance; // l (Yang et al. eq. 15)
}
params;

shared float lum[MAX_TILE * MAX_TILE];
shared vec3 red[64]; // x: sum of squared half differences along x, y: along y, z: sum of luma
shared vec2 red_n[64]; // pair counts along x and y
shared float red_count[64]; // pixels

vec3 srgb_to_linear(vec3 c) {
	return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
}

void main() {
	ivec2 tile = ivec2(gl_WorkGroupID.xy);
	ivec2 base = tile * params.tile_size;
	uint li = gl_LocalInvocationIndex;
	ivec2 ts = min(params.tile_size, ivec2(MAX_TILE));
	ivec2 src_max = textureSize(source_image, 0) - 1;

	// The tile's pixels' linear luma (I = 0.299 R + 0.587 G + 0.114 B of linear RGB, Yang et al. eq. 25), read at
	// each internal pixel's centre.
	for (int y = int(gl_LocalInvocationID.y); y < ts.y; y += 8) {
		for (int x = int(gl_LocalInvocationID.x); x < ts.x; x += 8) {
			ivec2 p = base + ivec2(x, y);
			float l = -1.0; // outside the drawn part
			if (all(lessThan(p, params.render_size))) {
				ivec2 sp = min(ivec2((vec2(p) + 0.5) * params.source_scale), src_max);
				vec3 c = texelFetch(source_image, sp, 0).rgb;
				if ((params.flags & FLAG_DECODE_SRGB) != 0u) {
					c = srgb_to_linear(clamp(c, vec3(0.0), vec3(1.0)));
				}
				l = clamp(dot(c, vec3(0.299, 0.587, 0.114)), 0.0, 1.0);
			}
			lum[y * MAX_TILE + x] = l;
		}
	}
	barrier();

	// E = || I * [-0.5, 0.5] ||_2 along each axis (eq. 2-3), over the pairs inside the tile.
	vec3 acc = vec3(0.0);
	vec2 acc_n = vec2(0.0);
	float count = 0.0;
	for (int y = int(gl_LocalInvocationID.y); y < ts.y; y += 8) {
		for (int x = int(gl_LocalInvocationID.x); x < ts.x; x += 8) {
			float l = lum[y * MAX_TILE + x];
			if (l < 0.0) {
				continue;
			}
			acc.z += l;
			count += 1.0;
			if (x > 0) {
				float lx = lum[y * MAX_TILE + x - 1];
				if (lx >= 0.0) {
					float d = (l - lx) * 0.5;
					acc.x += d * d;
					acc_n.x += 1.0;
				}
			}
			if (y > 0) {
				float ly = lum[(y - 1) * MAX_TILE + x];
				if (ly >= 0.0) {
					float d = (l - ly) * 0.5;
					acc.y += d * d;
					acc_n.y += 1.0;
				}
			}
		}
	}
	red[li] = acc;
	red_n[li] = acc_n;
	red_count[li] = count;
	barrier();
	for (uint s = 32; s > 0; s >>= 1) {
		if (li < s) {
			red[li] += red[li + s];
			red_n[li] += red_n[li + s];
			red_count[li] += red_count[li + s];
		}
		barrier();
	}
	if (li == 0) {
		vec4 o = vec4(0.0); // w = 0: no pixel, the tile stays at full rate
		if (red_count[0] > 0.0) {
			vec2 e = vec2(red_n[0].x > 0.0 ? sqrt(red[0].x / red_n[0].x) : 0.0, red_n[0].y > 0.0 ? sqrt(red[0].y / red_n[0].y) : 0.0);
			float mean = red[0].z / red_count[0];
			vec4 carried = (params.flags & FLAG_CARRIED) != 0u ? texelFetch(tile_carried, tile, 0) : vec4(0.0, 0.0, 1.0, 1.0);
			o = vec4(max(carried.xy, e / max(mean + params.environment_luminance, 1e-6) * carried.zw), mean, 1.0);
		}
		imageStore(tile_stats, tile, o);
	}
}

#endif // MODE_ANALYSE

// The tile's five samples: its centre and four inset corners.
const vec2 TILE_SAMPLES[5] = vec2[](vec2(0.5, 0.5), vec2(0.2, 0.2), vec2(0.8, 0.2), vec2(0.2, 0.8), vec2(0.8, 0.8));

#ifdef MODE_KEEP

layout(set = 0, binding = 0) uniform sampler2D depth_buffer;
layout(r32f, set = 0, binding = 1) uniform restrict writeonly image2D tile_depths; // five texels a tile, side by side

layout(push_constant, std430) uniform Params {
	ivec2 render_size; // The part of the internal-size buffers drawn this frame, at the origin (dynamic resolution).
	ivec2 tile_size;
}
params;

void main() {
	ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(tile * params.tile_size, params.render_size))) {
		return;
	}
	for (int i = 0; i < 5; i++) {
		vec2 px = min((vec2(tile) + TILE_SAMPLES[i]) * vec2(params.tile_size), vec2(params.render_size) - 0.5);
		imageStore(tile_depths, ivec2(tile.x * 5 + i, tile.y), vec4(texelFetch(depth_buffer, ivec2(px), 0).x));
	}
}

#endif // MODE_KEEP

#if defined(MODE_RATE) || defined(MODE_MOVE)

#define FLAG_VALID 1u // frame N's analysis is there (else every tile shades at full rate)
#define FLAG_REPROJECT 2u // the depth is this frame's (after the prepass): reproject into frame N
#define FLAG_QUARTER 4u // the device shades 4-wide coarse pixels
#define FLAG_STATS 8u // count the tiles per rate (BERLENGA_VRS_STATS)
#define FLAG_FAR 16u // with FLAG_REPROJECT, no depth: every point is far, which is exact for a turning camera
#define FLAG_MOVED 32u // MODE_MOVE carried frame N's tiles to this frame: read them in place
#define FLAG_ACCUMULATED 64u // the analysed picture is accumulated over frames (TAA, DLSS, FSR 2)

layout(set = 0, binding = 0) uniform sampler2D tile_stats;
layout(set = 0, binding = 1) uniform sampler2D depth_buffer; // MODE_RATE: this frame's; MODE_MOVE: MODE_KEEP's tile_depths of frame N
// Per tile of this frame, the worst error ratio along x and along y of what landed there, then the ratios of the carried
// point that landed there (float bits, 0: nothing did).
layout(set = 0, binding = 4, std430) buffer restrict Moved {
	uint data[];
}
moved;

#ifdef MODE_RATE
layout(r8ui, set = 0, binding = 2) uniform restrict writeonly uimage2D rate_image;
// For this frame's MODE_ANALYSE. xy: the error the tile carries on, 0 where its picture is to be measured afresh.
// zw: what the picture's own differences count for: a fragment w pixels wide shows an even ramp's slope sqrt(w) too high.
layout(rgba16f, set = 0, binding = 5) uniform restrict writeonly image2D tile_carried;
layout(set = 0, binding = 3, std430) buffer restrict Stats {
	uint counts[16];
}
stats;
#endif

layout(push_constant, std430) uniform Params {
	mat4 reprojection; // This frame's clip space to frame N's (debug_effects.cpp's motion vector reprojection); MODE_MOVE: the inverse.
	ivec2 tiles; // The rate image's size.
	ivec2 tile_size;
	ivec2 render_size; // The part of the internal-size buffers this frame draws, at the origin (dynamic resolution).
	float sensitivity; // t (Yang et al. eq. 15)
	float pad;
	uint flags;
	uint frame;
	ivec2 analysed_size; // The part frame N drew: tile_stats' grid.
}
params;

// This frame's carried point, in pixels from the tile's corner: a pixel's centre.
vec2 carried_point() {
	vec2 u = vec2(uvec2(params.frame * 3242174889u, params.frame * 2447445414u) >> 8u) / 16777216.0;
	return floor(u * vec2(params.tile_size)) + 0.5;
}

#endif // MODE_RATE || MODE_MOVE

#ifdef MODE_MOVE

void main() {
	ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(tile * params.tile_size, params.analysed_size)) || any(greaterThanEqual(tile, params.tiles))) {
		return;
	}
	vec4 s = texelFetch(tile_stats, tile, 0);
	// A tile without a pixel, or ratios of 1 and more, are full rate wherever they land.
	vec2 ratio = s.w < 0.5 ? vec2(1.0) : clamp(s.xy / max(params.sensitivity, 1e-6), vec2(1e-6), vec2(1.0));
	uvec2 bits = floatBitsToUint(ratio);
	ivec2 drawn = min((params.render_size + params.tile_size - 1) / params.tile_size, params.tiles);
	for (int i = 0; i < 6; i++) { // The last: the carried point, at the centre's depth.
		vec2 px = i < 5 ? (vec2(tile) + TILE_SAMPLES[i]) * vec2(params.tile_size) : vec2(tile * params.tile_size) + carried_point();
		px = min(px, vec2(params.analysed_size) - 0.5);
		float depth = max(texelFetch(depth_buffer, ivec2(tile.x * 5 + i % 5, tile.y), 0).x, 1e-6); // the sky (0, reverse Z) as a far point
		vec4 clip = params.reprojection * vec4(px / vec2(params.analysed_size) * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
		if (clip.w <= 0.0) {
			continue; // now behind the camera
		}
		vec2 to = clamp((clip.xy / clip.w * 0.5 + 0.5) * vec2(params.render_size) / vec2(params.tile_size), vec2(-2.0), vec2(params.tiles) + 2.0);
		if (i == 5) {
			ivec2 t = ivec2(floor(to));
			if (all(greaterThanEqual(t, ivec2(0))) && all(lessThan(t, drawn))) {
				int at = (t.y * params.tiles.x + t.x) * 4 + 2;
				atomicMax(moved.data[at], bits.x);
				atomicMax(moved.data[at + 1], bits.y);
			}
			continue;
		}
		ivec2 base = ivec2(floor(to - 0.5));
		for (int j = 0; j < 4; j++) {
			ivec2 t = base + ivec2(j & 1, j >> 1);
			if (all(greaterThanEqual(t, ivec2(0))) && all(lessThan(t, drawn))) {
				int at = (t.y * params.tiles.x + t.x) * 4;
				atomicMax(moved.data[at], bits.x);
				atomicMax(moved.data[at + 1], bits.y);
			}
		}
	}
}

#endif // MODE_MOVE

#ifdef MODE_RATE

#include "motion_vector_inc.glsl"

// The quarter rate's error relative to the half rate's (eq. 14, fitted to the 1/f spectrum of natural images).
const float QUARTER_K = 2.13;

// A coarse tile shades at full rate for one turn in this many, each tile of a 4 x 4 block at its own: 1/16 of what coarse
// rates save. A turn is one frame, or as many as an accumulated picture needs to show the detail again.
const uint REFRESH_PERIOD = 16u;
const uint REFRESH_ACCUMULATED_FRAMES = 8u;

// x, y: the worst error ratio E / tau of the tile's samples in frame N (>= 1: full rate); returns false where a sample
// has no analysis (off the previous screen, or the tile had no pixel).
bool tile_ratio(ivec2 p_prev_tile, out vec2 r_ratio) {
	if (any(lessThan(p_prev_tile, ivec2(0))) || any(greaterThanEqual(p_prev_tile, params.tiles))) {
		r_ratio = vec2(1e6);
		return false;
	}
	if ((params.flags & FLAG_MOVED) != 0u) {
		int at = (p_prev_tile.y * params.tiles.x + p_prev_tile.x) * 4;
		uvec2 bits = uvec2(moved.data[at], moved.data[at + 1]);
		r_ratio = bits.x == 0u ? vec2(1e6) : uintBitsToFloat(bits);
		return bits.x != 0u; // nothing landed: just revealed
	}
	vec4 s = texelFetch(tile_stats, p_prev_tile, 0);
	if (s.w < 0.5) {
		r_ratio = vec2(1e6);
		return false;
	}
	r_ratio = s.xy / max(params.sensitivity, 1e-6); // Weber's law (eq. 15): tau = t (I + l), I + l divided out already
	return true;
}

// 0 = full, 1 = half, 2 = quarter rate along one axis (eq. 16).
int axis_level(float p_ratio) {
	if (p_ratio >= 1.0) {
		return 0;
	}
	return (QUARTER_K * p_ratio < 1.0) ? 2 : 1;
}

void main() {
	ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(tile, params.tiles))) {
		return;
	}
	if (any(greaterThanEqual(tile * params.tile_size, params.render_size))) {
		imageStore(rate_image, tile, uvec4(0)); // Past the drawn part: full rate, not counted.
		imageStore(tile_carried, tile, vec4(0.0, 0.0, 1.0, 1.0));
		return;
	}
	int lx = 0;
	int ly = 0;
	vec2 worst = vec2(1e6);
	vec2 judged = vec2(1e6); // The carried point's: the error to carry on while the tile is coarse.
	if ((params.flags & FLAG_VALID) != 0u && params.sensitivity > 0.0) {
		// Six samples: the tile's centre, four inset corners and the carried point, each reprojected into frame N (camera motion; a
		// disocclusion or a sample off the previous screen keeps the tile at full rate, as Yang et al. section 4).
		vec2 rendered = vec2(params.render_size);
		bool ok = true;
		worst = vec2(0.0);
		ivec2 centre_prev = tile; // In frame N's grid, which another render size lays out differently.
		for (int i = 0; i < 6 && ok; i++) {
			vec2 px = i < 5 ? (vec2(tile) + TILE_SAMPLES[i]) * vec2(params.tile_size) : vec2(tile * params.tile_size) + carried_point();
			px = min(px, rendered - 0.5);
			vec2 uv = px / rendered;
			vec2 prev_uv = uv;
			if ((params.flags & FLAG_REPROJECT) != 0u) {
				// The sky lies at depth 0 (reverse Z): a far point instead, so the reprojection stays finite.
				float depth = 1e-6;
				if ((params.flags & FLAG_FAR) == 0u) {
					depth = max(texelFetch(depth_buffer, ivec2(px), 0).x, depth);
				}
				prev_uv = uv + derive_motion_vector(uv, depth, params.reprojection);
			}
			if (any(isnan(prev_uv)) || any(isinf(prev_uv))) {
				ok = false;
				break;
			}
			ivec2 prev_tile = ivec2(floor(prev_uv * vec2(params.analysed_size) / vec2(params.tile_size)));
			if ((params.flags & FLAG_MOVED) != 0u) {
				prev_tile = tile;
			}
			if (i == 0) {
				centre_prev = prev_tile;
			}
			vec2 r;
			ok = tile_ratio(prev_tile, r);
			worst = max(worst, r);
			judged = r;
		}
		if ((params.flags & FLAG_MOVED) != 0u && ok) {
			int at = (tile.y * params.tiles.x + tile.x) * 4 + 2;
			uvec2 bits = uvec2(moved.data[at], moved.data[at + 1]);
			judged = bits.x == 0u ? worst : uintBitsToFloat(bits); // No carried point landed (moving closer spreads them).
		}
		if (ok) {
			lx = axis_level(worst.x);
			ly = axis_level(worst.y);
			// Neighbouring tiles at most one rate step apart (Yang et al. section 5): a tile next to a full-rate one
			// shades at half rate at most.
			const ivec2 nb[4] = ivec2[](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
			for (int i = 0; i < 4; i++) {
				vec2 r;
				tile_ratio(centre_prev + nb[i], r); // an unanalysed neighbour counts as full rate
				lx = min(lx, axis_level(r.x) + 1);
				ly = min(ly, axis_level(r.y) + 1);
			}
		}
	}
	if ((params.flags & FLAG_QUARTER) == 0u) {
		lx = min(lx, 1);
		ly = min(ly, 1);
	}
	if (lx == 2 && ly == 2) {
		// No 4 x 4 (Yang et al.'s default): the axis nearer its threshold steps back to half rate.
		if (worst.x > worst.y) {
			lx = 1;
		} else {
			ly = 1;
		}
	}
	// 1 x 4 and 4 x 1 are not shading rates.
	lx = min(lx, ly + 1);
	ly = min(ly, lx + 1);
	vec4 carried = vec4(0.0, 0.0, 1.0, 1.0);
	if (lx + ly > 0) {
		uint turn_frames = (params.flags & FLAG_ACCUMULATED) != 0u ? REFRESH_ACCUMULATED_FRAMES : 1u;
		uint slot = ((uint(tile.x) & 3u) + 4u * (uint(tile.y) & 3u)) * 7u; // * 7: the turns jump about in the block.
		bool refresh = (params.frame / turn_frames + slot) % REFRESH_PERIOD == 0u;
		if (refresh) {
			lx = 0;
			ly = 0;
		}
		if (!refresh || params.frame % turn_frames != turn_frames - 1u) {
			carried = vec4(judged * params.sensitivity, exp2(-0.5 * vec2(lx, ly)));
		}
	}
	imageStore(tile_carried, tile, carried);
	// VK_KHR_fragment_shading_rate attachment texel: (log2(width) << 2) | log2(height).
	uint rate = (uint(lx) << 2) | uint(ly);
	imageStore(rate_image, tile, uvec4(rate));
	if ((params.flags & FLAG_STATS) != 0u) {
		atomicAdd(stats.counts[rate], 1u);
	}
}

#endif // MODE_RATE
