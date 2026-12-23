#[compute]

#version 450

#VERSION_DEFINES

// Temporal reprojection of a sky shader's half resolution pass (render_mode
// half_res_reprojection): Schneider, "The Real-time Volumetric Cloudscapes of Horizon Zero
// Dawn" (Advances in Real-Time Rendering, SIGGRAPH 2015) and "Nubis" (2017). Each frame the
// pass draws one pixel of every 4x4 block (a Bayer order over 16 frames; 8x8 over 64 with
// rendering/environment/sky/reprojection_block); this resolve keeps the rest of the full resolution image
// from last frame, found by turning each pixel's view direction into last frame's camera. The sky is at
// infinity, so the direction is enough, unless a layer is set: then the point on it, drifted and seen from
// last frame's camera.
// Pixels last frame did not see take the new samples, upsampled.
// rendering/environment/sky/alternate_frames: the pass draws two pixels of each 8x8 block, four rows apart, every second frame, a
// regular grid of 8x4 blocks. The frames between only move the history along.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D new_samples; // ceil(size / block), the pass's output
layout(set = 0, binding = 1) uniform sampler2D history; // last frame's resolve
layout(set = 0, binding = 2, rgba16f) uniform restrict writeonly image2D dest;

// The layer the sky's content lies in (RenderingServer.sky_set_reprojection_layer), and the block size.
layout(set = 0, binding = 3, std140) uniform Layer {
	vec4 offset; // xyz: the camera's move less the layer's drift since last frame, in this frame's view space (m); w: on
	vec4 up; // xyz: the world's up in this frame's view space; w: the layer's height over the camera (m)
	vec4 misc; // x: the farthest distance taken (m), y: the block's width (4 or 8), z: some of the pass may not be drawn (16x16 settled, hidden blocks: alpha -1), w: depths on
	vec4 grid; // x: the block's height, half its width where the pass draws two frames' pixels at once
}
layer;

// Each pixel's distance to what it shows (the sky shader's REPROJECTION_DEPTH, m; 0 unknown or clear sky), with 8x8
// and 16x16: this frame's drawn pixels, last frame's resolve, and this frame's resolve.
layout(set = 0, binding = 4) uniform sampler2D new_depth;
layout(set = 0, binding = 5) uniform sampler2D depth_history;
layout(set = 0, binding = 6, r32f) uniform restrict writeonly image2D depth_dest;

layout(push_constant, std430) uniform Params {
	vec4 to_prev_view[3]; // this frame's view space to last frame's (columns)
	vec4 projection; // as sky.glsl: x offset, x scale, y offset, y scale
	vec4 prev_projection;
	ivec2 size;
	ivec2 offset; // the pixel of each block drawn this frame
	ivec2 low_size; // 0: the pass drew nothing this frame
	uint history_valid;
	uint drawn; // samples this frame's pixel has had since the history was reset, this one included
	float history_scale; // this frame's pre-exposure over the history's
	float resample; // 1: the second pass, the accumulated (unjittered) image resampled at this frame's TAA jitter
	vec2 jitter_uv; // that jitter in uv
}
params;

// Last frame's resolve through a Catmull-Rom filter from 9 bilinear taps (Jimenez, "Filmic SMAA",
// SIGGRAPH 2016 course; as TAA resolves do): a bilinear history blurs a little more every frame.
vec4 sample_history(vec2 uv) {
	vec2 tex_size = vec2(params.size);
	vec2 pos = uv * tex_size;
	vec2 center = floor(pos - 0.5) + 0.5;
	vec2 f = pos - center;
	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	vec2 w3 = f * f * (-0.5 + 0.5 * f);
	vec2 w12 = w1 + w2;
	vec2 tc0 = (center - 1.0) / tex_size;
	vec2 tc12 = (center + w2 / w12) / tex_size;
	vec2 tc3 = (center + 2.0) / tex_size;
	vec4 c = textureLod(history, vec2(tc0.x, tc0.y), 0.0) * (w0.x * w0.y) +
			textureLod(history, vec2(tc12.x, tc0.y), 0.0) * (w12.x * w0.y) +
			textureLod(history, vec2(tc3.x, tc0.y), 0.0) * (w3.x * w0.y) +
			textureLod(history, vec2(tc0.x, tc12.y), 0.0) * (w0.x * w12.y) +
			textureLod(history, vec2(tc12.x, tc12.y), 0.0) * (w12.x * w12.y) +
			textureLod(history, vec2(tc3.x, tc12.y), 0.0) * (w3.x * w12.y) +
			textureLod(history, vec2(tc0.x, tc3.y), 0.0) * (w0.x * w3.y) +
			textureLod(history, vec2(tc12.x, tc3.y), 0.0) * (w12.x * w3.y) +
			textureLod(history, vec2(tc3.x, tc3.y), 0.0) * (w3.x * w3.y);
	// The filter's negative lobes ring beside a hard edge, and a sunlit rim is many times brighter than the sky next to it:
	// the ring went below zero there and drew the rim a black outline. Held to the range of the four pixels round the point
	// (the deringing of AMD's FSR 2 upsampling and reprojection filters).
	ivec2 i0 = ivec2(floor(pos - 0.5));
	vec4 lo = vec4(1e20);
	vec4 hi = vec4(-1e20);
	for (int i = 0; i < 4; i++) {
		vec4 v = texelFetch(history, clamp(i0 + ivec2(i & 1, i >> 1), ivec2(0), params.size - 1), 0);
		lo = min(lo, v);
		hi = max(hi, v);
	}
	return clamp(c, lo, hi);
}

// Where a view direction at distance d (m; 0 at infinity) lay in last frame's screen, drifted with the layer.
bool prev_screen(vec3 p_view, float p_d, out vec2 r_uv) {
	vec3 view = p_d > 0.0 ? normalize(p_view) * p_d + layer.offset.xyz : p_view;
	vec3 prev_view = mat3(params.to_prev_view[0].xyz, params.to_prev_view[1].xyz, params.to_prev_view[2].xyz) * view;
	r_uv = vec2(0.0);
	if (prev_view.z >= -1e-5) {
		return false;
	}
	vec2 prev_ndc = vec2(prev_view.x / -prev_view.z * params.prev_projection.y - params.prev_projection.x,
			prev_view.y / -prev_view.z * params.prev_projection.w - params.prev_projection.z);
	r_uv = prev_ndc * 0.5 + 0.5;
	return all(greaterThanEqual(r_uv, vec2(0.0))) && all(lessThanEqual(r_uv, vec2(1.0)));
}

// Last frame's colour for this pixel, if last frame saw it; its distance, carried with it; and where it lay.
bool reproject(ivec2 px, out vec4 r_color, out float r_depth, out vec2 prev_uv) {
	prev_uv = vec2(0.0);
	r_color = vec4(0.0);
	r_depth = 0.0;
	if (params.history_valid == 0u) {
		return false;
	}
	vec2 ndc = (vec2(px) + 0.5) / vec2(params.size) * 2.0 - 1.0;
	vec3 view = vec3((ndc.x + params.projection.x) / params.projection.y, (ndc.y + params.projection.z) / params.projection.w, -1.0);
	float d = 0.0;
	if (layer.offset.w > 0.5 && layer.misc.w < 0.5) {
		// The point where the direction meets the layer (a plane at its height; past misc.x, as at infinity), seen
		// from last frame's camera before the layer drifted: the clouds' parallax and their drift both followed, so a
		// pixel waiting for its next sample keeps up with them.
		vec3 v = normalize(view);
		float h = dot(v, layer.up.xyz);
		d = layer.misc.x;
		if (layer.up.w * h > 1e-4) {
			d = min(layer.up.w / h, layer.misc.x);
		}
	}
	bool on = prev_screen(view, d, prev_uv);
	if (layer.misc.w > 0.5 && on) {
		// The pixel's own distance, read from last frame's depths where its direction landed, then once more where that
		// distance lands (a fixed-point step; a cloud's depth changes slowly across it). Clear sky (no depth) stays at
		// infinity: it neither drifts nor shows parallax. Through the plane it slid with the wind, and tiles drawn at
		// different moments then showed as a checker in the clear sky.
		for (int i = 0; i < 2; i++) {
			float dh = texelFetch(depth_history, clamp(ivec2(prev_uv * vec2(params.size)), ivec2(0), params.size - 1), 0).r;
			if (dh <= 0.0) {
				break;
			}
			d = dh;
			on = prev_screen(view, d, prev_uv);
			if (!on) {
				break;
			}
		}
	}
	if (!on) {
		return false;
	}
	if (layer.misc.w > 0.5) {
		r_depth = texelFetch(depth_history, clamp(ivec2(prev_uv * vec2(params.size)), ivec2(0), params.size - 1), 0).r;
		if (r_depth < 0.0) {
			return false; // a stand-in for sky the frame before had just revealed (main())
		}
	}
	r_color = sample_history(prev_uv);
	r_color.rgb *= params.history_scale; // alpha is the sky shader's coverage (opacity), not light
	return true;
}

// The history clamped to the range of this frame's samples around the pixel (min/max of the drawn pixels
// nearest it, as TAA resolves bound their history; Karis, "High Quality Temporal Supersampling", SIGGRAPH
// 2014): clouds that drifted or grew while the pixel waited 16 frames for its next sample don't trail behind.
// A min/max box, not variance clipping, so thin bright detail (lit cloud edges) narrower than the 4-pixel
// sample spacing is kept.
// The box is bilinear in the pixel's position: the 3x3 boxes round each of the four drawn pixels about it,
// weighted by its distance to each. A box taken round the nearest drawn pixel alone jumped where that pixel
// changed, every 4 pixels, and wherever a single sample's noise pulled it in, the converged history was cut
// along that 4-pixel grid: cloud edges came out stair-stepped and plate edges as short vertical streaks.
vec4 clamp_history(ivec2 px, vec4 p_prev) {
	vec2 g = (vec2(px) - vec2(params.offset)) / vec2(layer.misc.y, layer.grid.x);
	ivec2 c0 = ivec2(floor(g));
	vec2 f = g - vec2(c0);
	// The 4x4 drawn pixels round the four (the drawn pixels themselves, not bilinear taps, which would
	// dilute a lone bright sample). Where the rows are half as far apart, 5 of them make a box as tall as 3 do otherwise:
	// a smaller one would pull more of the converged history toward single noisy samples.
	int reach = layer.grid.x < layer.misc.y ? 2 : 1;
	int rows = 2 * reach + 2;
	vec4 s[24];
	for (int y = 0; y < rows; y++) {
		for (int x = 0; x < 4; x++) {
			s[y * 4 + x] = texelFetch(new_samples, clamp(c0 + ivec2(x - 1, y - reach), ivec2(0), params.low_size - 1), 0);
		}
	}
	bool settled = layer.misc.z > 0.5;
	if (settled) {
		// 16x16 settled, or a hidden part of the screen: most tiles were not drawn this frame. Clamped to the one or two that were, the history would
		// lose all its detail, so a settled pixel keeps its history (its drift followed by the layer) and only where
		// the neighbourhood was drawn in full (a revealed region) is it bounded.
		int n = 0;
		for (int i = 0; i < rows * 4; i++) {
			n += s[i].a < -0.5 ? 0 : 1;
		}
		if (n < rows * 4) {
			return p_prev;
		}
	}
	vec4 lo = vec4(0.0);
	vec4 hi = vec4(0.0);
	for (int cy = 0; cy < 2; cy++) {
		for (int cx = 0; cx < 2; cx++) {
			vec4 l = vec4(1e20);
			vec4 h = vec4(-1e20);
			for (int y = 0; y < rows - 1; y++) {
				for (int x = 0; x < 3; x++) {
					vec4 v = s[(cy + y) * 4 + cx + x];
					l = min(l, v);
					h = max(h, v);
				}
			}
			if (layer.misc.w > 0.5) {
				// 8x8 and 16x16 (pixels reprojected at their own depth): the box widened by half its range. Built from single
				// noisy samples 8 pixels apart, the bare box pulled converged history toward their extremes every frame
				// (frozen clouds: 40.7 dB off 4x4, 42.3 dB widened); the reprojection, not the clamp, now follows the motion.
				vec4 e = 0.5 * (h - l);
				l -= e;
				h += e;
			}
			float w = (cx == 0 ? 1.0 - f.x : f.x) * (cy == 0 ? 1.0 - f.y : f.y);
			lo += l * w;
			hi += h * w;
		}
	}
	return clamp(p_prev, lo, hi);
}

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, params.size))) {
		return;
	}
	if (params.resample > 0.5) {
		// The accumulation is kept unjittered (a still camera reads its history at the same pixel centres, untouched);
		// each frame's output is that image read once at the TAA jitter, so the temporal AA downstream sees the sky
		// where it expects it. Accumulating in jittered space resampled the whole history by the jitter's step every
		// frame, a sub-pixel shift that even the Catmull-Rom read softens, and the softening compounded: under TAA or
		// DLSS the clouds lost their crisp edges and fine billows within a second.
		imageStore(dest, px, sample_history((vec2(px) + 0.5) / vec2(params.size) + params.jitter_uv));
		return;
	}
	ivec2 block = ivec2(vec2(layer.misc.y, layer.grid.x) + 0.5);
	ivec2 q = px / block;
	ivec2 o = px % block;
	vec4 prev;
	float prev_depth;
	vec2 prev_uv;
	bool seen = reproject(px, prev, prev_depth, prev_uv);
	bool depths = layer.misc.w > 0.5;
	if (params.low_size.x == 0) {
		// No samples this frame (alternate_frames, which always keeps distances). The few pixels a slow turn reveals show the
		// history's edge for this one frame, marked by a negative distance so that the next frame's samples replace them.
		if (!seen) {
			prev = textureLod(history, prev_uv, 0.0);
			prev.rgb *= params.history_scale;
			prev_depth = -1.0;
		}
		imageStore(dest, px, prev);
		imageStore(depth_dest, px, vec4(prev_depth));
		return;
	}
	if (seen) {
		prev = clamp_history(px, prev);
	}
	bool settled = layer.misc.z > 0.5;
	if (all(equal(o, params.offset)) && all(lessThan(q, params.low_size)) && (!settled || texelFetch(new_samples, q, 0).a > -0.5)) {
		// Drawn this frame: averaged with what this pixel held, so the march's jitter, which
		// changes every frame, settles instead of showing. Its first sample replaces the upsampled
		// fill it held (blocky, a sixteenth of the pixels), the next ones make a running mean, then
		// an exponential mean over about the last twelve (the history clamp keeps it on the moving clouds; a weight of a
		// half left the jitter visible as a fixed checker across each 4x4 block, and kept the first
		// fill's blocks for several cycles; over four, thin hard-edged cloud such as a shelf never settled past a
		// grain, since an exponential mean's noise stops falling at its window). The march's starts are stratified
		// per pixel across its revisits (REPROJECTION_FRAME), so the mean converges well inside that window.
		vec4 fresh = texelFetch(new_samples, q, 0);
		float w = 1.0 / float(min(max(params.drawn, 1u), 12u));
		imageStore(dest, px, seen ? mix(prev, fresh, w) : fresh);
		if (depths) {
			// A drawn pixel's distance: its own, settling as its colour does; where this sample met no cloud (an edge's
			// jitter), the distance it had.
			float fd = texelFetch(new_depth, q, 0).r;
			imageStore(depth_dest, px, vec4(fd > 0.0 ? (seen && prev_depth > 0.0 ? mix(prev_depth, fd, w) : fd) : (seen ? prev_depth : 0.0)));
		}
		return;
	}
	if (seen) {
		imageStore(dest, px, prev);
		if (depths) {
			imageStore(depth_dest, px, vec4(prev_depth));
		}
		return;
	}
	if (depths) {
		// Not seen: the nearest drawn pixel's distance.
		vec2 g = (vec2(px) - vec2(params.offset)) / vec2(block);
		imageStore(depth_dest, px, vec4(texelFetch(new_depth, clamp(ivec2(round(g)), ivec2(0), params.low_size - 1), 0).r));
	}

	// Not seen last frame: this frame's samples, bilinear between the blocks' drawn pixels.
	vec2 low_uv = ((vec2(px) - vec2(params.offset)) / vec2(block) + 0.5) / vec2(params.low_size);
	bool gaps = false;
	if (settled) {
		ivec2 c = ivec2(floor(low_uv * vec2(params.low_size) - 0.5));
		for (int i = 0; i < 4; i++) {
			gaps = gaps || texelFetch(new_samples, clamp(c + ivec2(i & 1, i >> 1), ivec2(0), params.low_size - 1), 0).a < -0.5;
		}
	}
	if (gaps) {
		// Bilinear over the drawn tiles only (sky.glsl draws every tile last frame did not see, so the ones round a
		// revealed pixel normally are).
		vec2 g = low_uv * vec2(params.low_size) - 0.5;
		ivec2 c0 = ivec2(floor(g));
		vec2 f = g - vec2(c0);
		vec4 sum = vec4(0.0);
		float wsum = 0.0;
		for (int y = 0; y < 2; y++) {
			for (int x = 0; x < 2; x++) {
				vec4 v = texelFetch(new_samples, clamp(c0 + ivec2(x, y), ivec2(0), params.low_size - 1), 0);
				float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y) + 1e-4;
				if (v.a > -0.5) {
					sum += v * w;
					wsum += w;
				}
			}
		}
		imageStore(dest, px, wsum > 0.0 ? sum / wsum : vec4(0.0)); // no sample near: nothing, fully transparent (ALPHA is opacity)
		return;
	}
	imageStore(dest, px, textureLod(new_samples, low_uv, 0.0));
}
