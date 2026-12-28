#[compute]

#version 450

#VERSION_DEFINES

// The ray-traced GI tier's denoise and resolve (docs/ideas/raster-selective-rt-tier.md), after the gather
// (scene_raytracing_raygen.glsl, RT_HYBRID_GI) wrote one raw sample per block: its incoming radiance, world direction
// and first hit distance. Three modes, as idTech8's GI (Sousa, SIGGRAPH 2025 Advances) and AC Shadows' (Leblanc and
// Conte, SIGGRAPH 2025 Advances) run them:
//  0 temporal: the sample becomes the irradiance at its gather normal (RGB) and the luma L1 spherical harmonics of the
//    incoming light (AC Shadows' SH keeps direction in luma too), weighed by 1 / pdf of its cosine draw, and blends into the
//    history reprojected by position (rejected where it lies off the surface's plane or faces another way).
//  1 spatial: one axis of a separable bilateral blur on depth plane and normal (idTech8), wider while history is short.
//    Its output is never fed back into the history (Call of Duty MW4's variable rate tracing, SIGGRAPH 2026 Advances).
//  3 anti-firefly (between them): NRD ReLAX's RCRS clamp of a block's luma to its neighbours', not fed back.
//  2 resolve: per full-resolution pixel, a joint bilateral upsample of the four nearest blocks (Kopf et al., "Joint
//    Bilateral Upsampling", SIGGRAPH 2007), evaluated as irradiance with the pixel's own normal (normal-map detail
//    kept, idTech8's reason for SH) into the raster GI ambient buffer.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D depth_buffer; // raster depth, reverse Z (0 = nothing drawn)
layout(set = 0, binding = 1) uniform sampler2D normal_roughness_buffer; // view-space normal * 0.5 + 0.5
layout(rgba16f, set = 0, binding = 2) uniform restrict readonly image2D src0;
layout(rgba16f, set = 0, binding = 3) uniform restrict readonly image2D src1;
layout(rgba16f, set = 0, binding = 4) uniform restrict readonly image2D src2;
layout(rgba16f, set = 0, binding = 5) uniform restrict readonly image2D src3;
layout(rgba16f, set = 0, binding = 6) uniform restrict writeonly image2D dst0;
layout(rgba16f, set = 0, binding = 7) uniform restrict writeonly image2D dst1;
// The surface of each block when its history was written: its normal in that frame's view space (octahedral) and its
// distance from that camera, then the luma of its light over a few frames (FAST_FRAMES). The reflection half gathers from the same pixels, so it reads the diffuse half's. Written
// by the temporal pass alone.
layout(rgba16f, set = 0, binding = 9) uniform restrict readonly image2D src_normal;
layout(rgba16f, set = 0, binding = 10) uniform restrict writeonly image2D dst_normal;

layout(set = 0, binding = 8, std140) uniform Params {
	mat4 inv_projection; // this frame's, as the raster drew the depth
	mat4 cur_to_prev_view; // this frame's view space to the last frame's
	mat4 prev_projection;
	mat4 inv_view; // view to world (rotation used)
	ivec2 full_size;
	ivec2 block_size;
	uint block; // pixels a block spans on each axis (1, 2 or 4)
	uint frame; // the gather's RT_PARAM_FRAME_INDEX
	uint max_frames;
	uint history_valid; // 0 on the first frame or after a resize
	uint specular; // bit 0: the lower half of the block images holds reflection rays; bit 1: specular occlusion
	float trace_cutoff; // roughness from which no reflection ray is cast (the diffuse SH stands in)
	float trace_fade; // roughness band below the cutoff over which the traced reflection hands over to the SH
	int spec_rows; // the row the reflection half starts at: the buffers' block rows (block_size.y without dynamic resolution)
	ivec2 prev_full_size; // last frame's full_size and block_size, which the history was laid out by (dynamic resolution)
	ivec2 prev_block_size;
}
params;

layout(push_constant, std430) uniform Pass {
	int mode;
	int axis; // spatial: 0 horizontal, 1 vertical
	int step; // spatial: texels between taps
	int pad;
}
pass;

#define PI 3.14159265359
#define SH_Y1 0.488603
#define HALF_MAX 65000.0

// Must match rt_hgi_gather_pixel() in scene_raytracing_raygen.glsl.
ivec2 gather_pixel(ivec2 p_block) {
	uvec2 b = uvec2(p_block);
	uint k = params.block;
	uint h = b.x * 73856093u ^ b.y * 19349663u;
	h = (h ^ (h >> 13u)) * 0x5bd1e995u;
	uint o = (params.frame + (h >> 7u)) % (k * k);
	return min(ivec2(b * k) + ivec2(o % k, o / k), params.full_size - 1);
}

// The block images hold the diffuse gather in rows [0, block_size.y) and, with reflections on, the reflection rays in
// the rows from spec_rows (the raygen's launch is twice as tall; with dynamic resolution the reflection half stays at
// the buffers' rows while block_size follows the render size). Every pass keeps to its own half.
bool is_spec(ivec2 b) {
	return b.y >= params.spec_rows;
}

ivec2 half_origin(ivec2 b) {
	return ivec2(0, is_spec(b) ? params.spec_rows : 0);
}

bool in_half(ivec2 bt, ivec2 org, ivec2 p_size) {
	ivec2 q = bt - org;
	return all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, p_size));
}

bool in_half(ivec2 bt, ivec2 org) {
	return in_half(bt, org, params.block_size);
}

// The raster normal-roughness buffer's roughness (dynamic-object flag folded above 0.5).
float pixel_roughness(ivec2 p) {
	float w = texelFetch(normal_roughness_buffer, p, 0).w;
	return (w > 0.5 ? 1.0 - w : w) / (127.0 / 255.0);
}

float luma(vec3 c) {
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 view_position(ivec2 p_pixel, float p_depth) {
	vec2 d = (vec2(p_pixel) + 0.5) / vec2(params.full_size) * 2.0 - 1.0;
	vec4 v = params.inv_projection * vec4(d, p_depth, 1.0);
	return v.xyz / v.w;
}

vec3 view_normal(ivec2 p_pixel) {
	return normalize(texelFetch(normal_roughness_buffer, p_pixel, 0).xyz * 2.0 - 1.0);
}

// How much a neighbour at p_pos, p_n belongs to the surface at p_center, p_center_n: its distance off the centre's
// tangent plane against the centre's distance from the camera, and the angle between the normals.
float geometry_weight(vec3 p_center, vec3 p_center_n, vec3 p_pos, vec3 p_n) {
	float plane = abs(dot(p_center_n, p_pos - p_center)) / (0.01 * length(p_center) + 0.01);
	float nw = pow(max(dot(p_center_n, p_n), 0.0), 16.0);
	return exp(-plane * plane) * nw;
}

// The reflection half's history: radiance along the sampled reflection (the split-sum's prefiltered term, the raster
// frame applies its own BRDF), the hit distance and the roughness. Reprojected by the reflected image's position
// (the surface point pushed back along the view ray by the hit distance, Stachowiak 2015 and NRD ReBLUR's virtual
// motion) on smooth surfaces and by the surface itself on rough ones. A mirror's history is as long as any other: its
// hit-lighting noise needs it (8 frames left visible blotches on lavapipe), and the hit-distance test drops it where
// the reflected image changes.
vec2 reproject_uv(vec3 p_view, out float r_dist_prev) {
	vec3 pp = (params.cur_to_prev_view * vec4(p_view, 1.0)).xyz;
	vec4 clip = params.prev_projection * vec4(pp, 1.0);
	r_dist_prev = length(pp);
	return clip.w > 0.0 ? clip.xy / clip.w * 0.5 + 0.5 : vec2(-1.0);
}

vec2 oct_encode(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * mix(vec2(-1.0), vec2(1.0), greaterThanEqual(n.xy, vec2(0.0)));
}

vec3 oct_decode(vec2 e) {
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-n.z, 0.0);
	n.xy -= mix(vec2(-t), vec2(t), greaterThanEqual(n.xy, vec2(0.0)));
	return normalize(n);
}

// The angle past which a history's surface is another one: 45 degrees (Schied et al., "Spatiotemporal Variance-Guided
// Filtering", HPG 2017). The pixel a block gathers from changes every frame, so even a still camera reads the history
// between blocks and spreads light a few blocks along a surface, a recurrent blur (Zhdan, "ReBLUR", Ray Tracing Gems II,
// 2021) that hides noise well. Without this test and the plane's it also ran round edges: sky light under blocks.
#define HISTORY_MIN_COS 0.7071

void temporal_spec(ivec2 b) {
	const ivec2 org = half_origin(b);
	ivec2 p = gather_pixel(b - org);
	float z = texelFetch(depth_buffer, p, 0).r;
	vec4 raw0 = imageLoad(src0, b);
	vec4 raw1 = imageLoad(src1, b);
	if (z <= 0.0 || raw0.a < 0.5) { // nothing drawn, or rougher than the trace cutoff
		imageStore(dst0, b, vec4(0.0));
		imageStore(dst1, b, vec4(0.0));
		return;
	}
	vec3 pv = view_position(p, z);
	vec3 n_prev = mat3(params.cur_to_prev_view) * view_normal(p);
	float r = pixel_roughness(p);
	float hit = raw1.w > 0.0 ? raw1.w : 1000.0; // a miss reflects the sky, far away
	vec3 s0 = raw0.rgb;

	vec3 h0 = vec3(0.0);
	float hlen = 0.0;
	float hhit = 0.0;
	float hw = 0.0;
	if (params.history_valid != 0u) {
		float dist_prev;
		vec2 uv_surface = reproject_uv(pv, dist_prev);
		float dist_virtual;
		vec2 uv_virtual = reproject_uv(pv + normalize(pv) * hit, dist_virtual);
		float f = 1.0 - smoothstep(0.1, max(params.trace_cutoff, 0.11), r);
		vec2 uv = (uv_virtual.x < 0.0) ? uv_surface : mix(uv_surface, uv_virtual, f);
		if (uv.x >= 0.0) {
			vec2 bq = uv * vec2(params.prev_full_size) / float(params.block) - 0.5;
			ivec2 b0 = ivec2(floor(bq));
			vec2 fr = bq - vec2(b0);
			for (int i = 0; i < 4; i++) {
				ivec2 o = ivec2(i & 1, i >> 1);
				ivec2 bt = b0 + o + org;
				if (!in_half(bt, org, params.prev_block_size)) {
					continue;
				}
				vec4 t0 = imageLoad(src2, bt);
				vec4 t1 = imageLoad(src3, bt);
				// The history's surface where the surface reprojects (a disocclusion fails), of a like roughness.
				// On a smooth surface the reflected image must also stand where it stood: a hit distance far from the
				// history's means the virtual motion missed (another object in the reflection, NRD ReBLUR's hit
				// distance confidence); rough lobes mix many distances and skip the test.
				bool image_moved = r < 0.2 && abs(t1.x - hit) > 0.2 * hit + 0.1;
				if (t0.a <= 0.0 || abs(t1.w - dist_prev) > 0.08 * dist_prev + 0.05 || abs(t1.y - r) > 0.1 || image_moved ||
						dot(n_prev, oct_decode(imageLoad(src_normal, bt - org).xy)) < HISTORY_MIN_COS) {
					continue;
				}
				float bw = (o.x == 1 ? fr.x : 1.0 - fr.x) * (o.y == 1 ? fr.y : 1.0 - fr.y);
				h0 += t0.rgb * bw;
				hlen += t0.a * bw;
				hhit += t1.x * bw;
				hw += bw;
			}
		}
	}
	float max_n = float(max(params.max_frames, 1u));
	float n = 1.0;
	vec3 o0 = s0;
	float ohit = hit;
	if (hw > 1e-3) {
		h0 /= hw;
		n = min(hlen / hw + 1.0, max_n);
		o0 = mix(h0, s0, 1.0 / n);
		ohit = mix(hhit / hw, hit, 1.0 / n);
	}
	imageStore(dst0, b, vec4(clamp(o0, vec3(0.0), vec3(HALF_MAX)), n));
	imageStore(dst1, b, vec4(ohit, r, 0.0, length(pv)));
}

// One block of the last frame's history, if its surface is the one the point p_pos (last view space) lies on: within
// p_pos's distance of its plane that the filters below allow (geometry_weight()), and facing the same way.
void add_history(ivec2 bt, vec3 p_pos, vec3 p_n, float p_weight, inout vec4 r_h0, inout vec4 r_h1, inout float r_fast, inout float r_weight) {
	if (any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.prev_block_size))) {
		return;
	}
	vec4 t0 = imageLoad(src2, bt);
	if (t0.a <= 0.0) {
		return;
	}
	vec4 t1 = imageLoad(src3, bt); // w: its plane's offset from that camera
	vec4 surface = imageLoad(src_normal, bt);
	vec3 nt = oct_decode(surface.xy);
	if (dot(p_n, nt) < HISTORY_MIN_COS || abs(dot(nt, p_pos) - t1.w) > 0.01 * length(p_pos) + 0.01) {
		return;
	}
	r_h0 += t0 * p_weight;
	r_h1 += t1 * p_weight;
	r_fast += surface.w * p_weight;
	r_weight += p_weight;
}

// The same for grass, leaves and hair, whose surfaces are narrower than a block: the pixel it gathers from lands on
// another blade every frame, so no history lies on this one's plane and each frame would start anew (flicker). AC Shadows
// drops the normal, relaxes the test and looks at 16 blocks for its vegetation (Leblanc and Conte, SIGGRAPH 2025
// Advances, "Vegetation disocclusion"); here the geometry tells, not a material: it runs only where nothing nearby was
// on the surface, which next to anything wider than a block or two does not happen.
void add_history_near(ivec2 bt, float p_distance, float p_weight, inout vec4 r_h0, inout vec4 r_h1, inout float r_fast, inout float r_weight) {
	if (any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.prev_block_size))) {
		return;
	}
	vec4 t0 = imageLoad(src2, bt);
	vec4 surface = imageLoad(src_normal, bt);
	if (t0.a <= 0.0 || abs(surface.z - p_distance) > 0.08 * p_distance + 0.05) {
		return;
	}
	r_h0 += t0 * p_weight;
	r_h1 += imageLoad(src3, bt) * p_weight;
	r_fast += surface.w * p_weight;
	r_weight += p_weight;
}

// How much of its history's length a block keeps, 1 while the light stands still: a lamp that goes out would otherwise fade
// over max_frames. NRD's antilag (ReBLUR, ReLAX) shortens the history where it differs from a fast one of a few frames by
// more than the noise, and so does this. The two are compared block by block over 5x5 blocks around: what sets the blocks
// apart cancels, and the spread of the differences is their noise (a paired t-test), so no variance is kept.
#define FAST_FRAMES 6.0
#define CHANGE_T2 36.0 // squared t past which the light has changed; high, since neighbours share samples through the reprojection's blur
float history_kept(ivec2 b0) {
	float sum = 0.0;
	float sum2 = 0.0;
	float level = 0.0;
	float count = 0.0;
	for (int i = 0; i < 25; i++) {
		ivec2 bt = b0 + ivec2(i % 5 - 2, i / 5 - 2);
		if (any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.prev_block_size))) {
			continue;
		}
		vec4 t0 = imageLoad(src2, bt);
		if (t0.a < FAST_FRAMES) {
			continue;
		}
		float y = luma(t0.rgb);
		float d = imageLoad(src_normal, bt).w - y;
		sum += d;
		sum2 += d * d;
		level += y;
		count += 1.0;
	}
	if (count < 9.0 || abs(sum) < 0.03 * level) {
		return 1.0; // too few to tell, or too little to see
	}
	float variance = max(sum2 - sum * sum / count, 0.0) / (count - 1.0);
	return min(CHANGE_T2 * variance * count / (sum * sum), 1.0);
}

void temporal(ivec2 b) {
	if (is_spec(b)) {
		temporal_spec(b);
		return;
	}
	ivec2 p = gather_pixel(b);
	float z = texelFetch(depth_buffer, p, 0).r;
	vec4 raw0 = imageLoad(src0, b);
	vec4 raw1 = imageLoad(src1, b);
	// Variable rate (raygen, COD MW4's VRRT): a block whose history was full may trace no ray this frame (raw alpha
	// -1); its history carries on without a sample, its length unchanged.
	const bool skipped = raw0.a < -0.5;
	if (z <= 0.0 || (raw0.a < 0.5 && !skipped)) {
		imageStore(dst0, b, vec4(0.0));
		imageStore(dst1, b, vec4(0.0));
		return;
	}
	vec3 pv = view_position(p, z);
	vec3 nv = view_normal(p);
	vec3 nw = normalize(mat3(params.inv_view) * nv);
	float plane = dot(nv, pv);

	// The first image keeps the irradiance at the gather normal itself, E = pi L for a cosine draw (unbiased, no 1/cos
	// weight); the second the luma L1 SH, L_1m = L Y_1m(w) / pdf(w), pdf = cos / pi, a grazing draw capped at cos 0.1.
	// L0 + L1 SH alone cannot hold light from one side: for light at angle t from the normal it gives E/4 + E cos(t)/2
	// against E cos(t) (Ramamoorthi and Hanrahan's L2 band carries the rest; the ZH3 paper, Roughton et al. 2024, fits
	// it back only in part), which read a sky-lit wall 25% dark and the floor 34% bright. So the SH serves only for the
	// change of irradiance between the gather normal and another (the resolve's normal-mapped pixel, the reflection).
	float c = max(dot(raw1.xyz, nw), 0.1);
	float w = PI / c;
	vec3 s0 = raw0.rgb * PI;
	vec3 s1 = raw1.xyz * (luma(raw0.rgb) * SH_Y1 * w);

	vec4 h0 = vec4(0.0);
	vec4 h1 = vec4(0.0);
	float fast = 0.0; // luma of the irradiance over the last FAST_FRAMES
	float kept = 1.0;
	float hw = 0.0;
	if (params.history_valid != 0u) {
		vec3 pp = (params.cur_to_prev_view * vec4(pv, 1.0)).xyz;
		vec3 n_prev = mat3(params.cur_to_prev_view) * nv;
		vec4 clip = params.prev_projection * vec4(pp, 1.0);
		if (clip.w > 0.0) {
			vec2 bq = (clip.xy / clip.w * 0.5 + 0.5) * vec2(params.prev_full_size) / float(params.block) - 0.5;
			ivec2 b0 = ivec2(floor(bq));
			vec2 f = bq - vec2(b0);
			for (int i = 0; i < 4; i++) {
				ivec2 o = ivec2(i & 1, i >> 1);
				add_history(b0 + o, pp, n_prev, (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y), h0, h1, fast, hw);
			}
			// None of the four on this surface, as where a block spans an edge and its pixels take turns: the nine
			// nearest (Schied et al. 2017).
			if (hw <= 1e-3) {
				h0 = vec4(0.0);
				h1 = vec4(0.0);
				fast = 0.0;
				hw = 0.0;
				b0 = ivec2(round(bq));
				for (int i = 0; i < 9; i++) {
					ivec2 bt = b0 + ivec2(i % 3 - 1, i / 3 - 1);
					vec2 d = vec2(bt) - bq;
					add_history(bt, pp, n_prev, exp(-dot(d, d)), h0, h1, fast, hw);
				}
			}
			if (hw <= 1e-3) {
				h0 = vec4(0.0);
				h1 = vec4(0.0);
				fast = 0.0;
				hw = 0.0;
				b0 = ivec2(floor(bq)) - 1;
				const float dist_prev = length(pp);
				for (int i = 0; i < 16; i++) {
					ivec2 bt = b0 + ivec2(i & 3, i >> 2);
					vec2 d = vec2(bt) - bq;
					add_history_near(bt, dist_prev, exp(-dot(d, d)), h0, h1, fast, hw);
				}
			}
			if (hw > 1e-3 && !skipped) {
				kept = history_kept(ivec2(round(bq)));
			}
		}
	}
	float len = 0.0;
	if (hw > 1e-3) {
		h0 /= hw;
		h1 /= hw;
		fast /= hw;
		len = h0.a * kept;
	}
	if (!skipped) {
		fast = mix(fast, luma(s0), 1.0 / min(len + 1.0, FAST_FRAMES));
	}
	imageStore(dst_normal, b, vec4(oct_encode(nv), length(pv), min(fast, HALF_MAX)));
	if (skipped) {
		// -1: a surface without light, which the passes after this read as none; the performance counters count it.
		imageStore(dst0, b, hw > 1e-3 ? vec4(h0.rgb, len) : vec4(0.0, 0.0, 0.0, -1.0));
		imageStore(dst1, b, hw > 1e-3 ? vec4(h1.xyz, plane) : vec4(0.0));
		return;
	}
	float n = min(len + 1.0, float(max(params.max_frames, 1u)));
	float a = 1.0 / n;
	vec3 o0 = hw > 1e-3 ? mix(h0.rgb, s0, a) : s0;
	vec3 o1 = hw > 1e-3 ? mix(h1.xyz, s1, a) : s1;
	imageStore(dst0, b, vec4(clamp(o0, vec3(0.0), vec3(HALF_MAX)), n));
	imageStore(dst1, b, vec4(clamp(o1, vec3(-HALF_MAX), vec3(HALF_MAX)), plane));
}

// Fireflies, after the history and never fed back into it (so the history keeps the sample's whole energy): NRD
// ReLAX's anti-firefly, a cross-bilateral rank-conditioned rank-selection filter (RCRS) that clamps the block's luma
// to the range of its eight neighbours on the same surface (NRD Shaders/RELAX_AntiFirefly.cs.hlsl). An isolated
// spike leaves; light that its neighbours share stays.
void anti_firefly(ivec2 b) {
	vec4 c0 = imageLoad(src0, b);
	vec4 c1 = imageLoad(src1, b);
	if (c0.a <= 0.0) {
		imageStore(dst0, b, c0);
		imageStore(dst1, b, c1);
		return;
	}
	const bool spec = is_spec(b);
	const ivec2 org = half_origin(b);
	ivec2 p = gather_pixel(b - org);
	vec3 pc = view_position(p, texelFetch(depth_buffer, p, 0).r);
	vec3 nc = view_normal(p);
	float lo = 1e30;
	float hi = -1.0;
	for (int i = 0; i < 9; i++) {
		ivec2 bt = b + ivec2(i % 3 - 1, i / 3 - 1);
		if (i == 4 || !in_half(bt, org)) {
			continue;
		}
		vec4 t0 = imageLoad(src0, bt);
		ivec2 pt = gather_pixel(bt - org);
		float zt = texelFetch(depth_buffer, pt, 0).r;
		if (t0.a <= 0.0 || zt <= 0.0 || geometry_weight(pc, nc, view_position(pt, zt), view_normal(pt)) < 0.1) {
			continue;
		}
		float y = luma(t0.rgb);
		lo = min(lo, y);
		hi = max(hi, y);
	}
	float y = luma(c0.rgb);
	if (hi >= 0.0 && y > 1e-6) {
		float k = clamp(y, lo, hi) / y;
		c0.rgb *= k;
		if (!spec) { // the reflection half's second image is hit distance and roughness, not light
			c1.xyz *= k;
		}
	}
	imageStore(dst0, b, c0);
	imageStore(dst1, b, c1);
}

void spatial(ivec2 b) {
	vec4 c0 = imageLoad(src0, b);
	vec4 c1 = imageLoad(src1, b);
	if (c0.a <= 0.0) {
		imageStore(dst0, b, c0);
		imageStore(dst1, b, c1);
		return;
	}
	const bool spec = is_spec(b);
	const ivec2 org = half_origin(b);
	ivec2 p = gather_pixel(b - org);
	vec3 pc = view_position(p, texelFetch(depth_buffer, p, 0).r);
	vec3 nc = view_normal(p);
	// Reflections blur with their lobe: none for a mirror, the full kernel from roughness 0.25 (as NRD ReBLUR scales its
	// specular radius by roughness), and only among taps of a like roughness.
	const float rc = spec ? c1.y : 1.0;
	const float lobe = spec ? smoothstep(0.05, 0.25, rc) : 1.0;
	if (lobe <= 0.0) {
		imageStore(dst0, b, c0);
		imageStore(dst1, b, c1);
		return;
	}
	// Wider while the history is short (ReBLUR's idea, NRD): steps of pass.step texels, doubled for a young history.
	int step = pass.step * (c0.a < 0.25 * float(params.max_frames) ? 2 : 1);
	ivec2 dir = pass.axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
	vec4 a0 = c0;
	vec3 a1 = c1.xyz;
	float aw = 1.0;
	for (int i = -3; i <= 3; i++) {
		if (i == 0) {
			continue;
		}
		ivec2 bt = b + dir * (i * step);
		if (!in_half(bt, org)) {
			continue;
		}
		vec4 t0 = imageLoad(src0, bt);
		if (t0.a <= 0.0) {
			continue;
		}
		ivec2 pt = gather_pixel(bt - org);
		float zt = texelFetch(depth_buffer, pt, 0).r;
		if (zt <= 0.0) {
			continue;
		}
		vec4 t1 = imageLoad(src1, bt);
		float g = exp(-float(i * i) / 8.0) * geometry_weight(pc, nc, view_position(pt, zt), view_normal(pt));
		if (spec) {
			g *= lobe * max(1.0 - abs(t1.y - rc) * 10.0, 0.0);
		}
		a0.rgb += t0.rgb * g;
		a1 += t1.xyz * g;
		aw += g;
	}
	imageStore(dst0, b, vec4(a0.rgb / aw, c0.a));
	imageStore(dst1, b, vec4(a1 / aw, c1.w));
}

void resolve(ivec2 p) {
	float z = texelFetch(depth_buffer, p, 0).r;
	if (z <= 0.0) {
		imageStore(dst0, p, vec4(0.0));
		imageStore(dst1, p, vec4(0.0));
		return;
	}
	vec3 pv = view_position(p, z);
	vec3 nv = view_normal(p);
	vec2 bq = (vec2(p) + 0.5) / float(params.block) - 0.5;
	ivec2 b0 = ivec2(floor(bq));
	vec2 f = bq - vec2(b0);
	vec3 l0 = vec3(0.0);
	vec3 l1 = vec3(0.0);
	float wsum = 0.0;
	vec3 l0_any = vec3(0.0);
	float wany = 0.0;
	vec3 ng_sum = vec3(0.0); // the gathered normals (view space), weighed as their irradiance
	for (int i = 0; i < 4; i++) {
		ivec2 o = ivec2(i & 1, i >> 1);
		ivec2 bt = clamp(b0 + o, ivec2(0), params.block_size - 1);
		vec4 t0 = imageLoad(src0, bt);
		if (t0.a <= 0.0) {
			continue;
		}
		vec3 t1 = imageLoad(src1, bt).xyz;
		float bw = max((o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y), 1e-3);
		ivec2 pt = gather_pixel(bt);
		float zt = texelFetch(depth_buffer, pt, 0).r;
		vec3 nt = view_normal(pt);
		float g = zt > 0.0 ? geometry_weight(pv, nv, view_position(pt, zt), nt) : 0.0;
		ng_sum += nt * (bw * g);
		l0 += t0.rgb * (bw * g);
		l1 += t1 * (bw * g);
		wsum += bw * g;
		l0_any += t0.rgb * bw;
		wany += bw;
	}
	if (wany <= 0.0) {
		imageStore(dst0, p, vec4(0.0));
		imageStore(dst1, p, vec4(0.0));
		return;
	}
	// No neighbour on this surface (a thin edge): the plain bilinear mean rather than nothing.
	if (wsum > 1e-4) {
		l0 /= wsum;
		l1 /= wsum;
	} else {
		l0 = l0_any / wany;
		l1 = vec3(0.0); // their light's direction says nothing about this surface: moved to its normal it could turn black
	}
	// The irradiance gathered at the blocks' normals, moved to the pixel's own normal by the L1 SH's change between the
	// two (Ramamoorthi and Hanrahan 2001: A1 = 2 pi / 3); the colour stays the gathered one. Exact on a flat surface.
	vec3 nw = normalize(mat3(params.inv_view) * nv);
	vec3 ng = length(ng_sum) > 1e-6 ? normalize(mat3(params.inv_view) * ng_sum) : nw;
	float y0 = luma(l0);
	float ey = max(y0 + (2.0 * PI / 3.0) * SH_Y1 * dot(l1, nw - ng), 0.0);
	vec3 e = y0 > 1e-8 ? l0 * (ey / y0) : vec3(0.0);
	imageStore(dst0, p, vec4(e / PI, 1.0));

	// Specular (docs/ideas/raster-selective-rt-tier.md, step 2). The raster frame's indirect specular is the sky's or a
	// probe's light with no occlusion: an interior floor shines with the sky. The SH this gather keeps holds the light
	// that reaches the pixel, so where no reflection ray is traced its irradiance along the reflected direction stands
	// in (AC Shadows' rough specular, Leblanc and Conte, SIGGRAPH 2025 Advances): sky occlusion for every surface.
	// Smoother than the trace cutoff, the traced reflections, upsampled as the diffuse is and handed over to the SH over
	// the fade band (Lumen's MaxRoughnessToTrace and RoughnessFadeLength). The raster frame applies its own BRDF.
	const bool traced = (params.specular & 1u) != 0u;
	const bool occlusion = (params.specular & 2u) != 0u;
	if (!traced && !occlusion) {
		imageStore(dst1, p, vec4(0.0));
		return;
	}
	float r = pixel_roughness(p);
	vec3 refl_dir = reflect(normalize(mat3(params.inv_view) * normalize(pv)), nw);
	float ry = max(y0 + (2.0 * PI / 3.0) * SH_Y1 * dot(l1, refl_dir - ng), 0.0);
	// Irradiance / pi along the reflection, over the part of its cosine lobe that lies above the surface: the gather holds
	// no light from below it, and the raster frame's BRDF term already leaves that part out. Under an even sky L the L1 SH
	// gives L (1 + cos t) / 2 at angle t from the normal, half at a grazing view; without the division a floor's rough
	// reflection of the sky came out at 60% of the path traced one.
	float above = 0.5 + 0.5 * max(dot(refl_dir, ng), 0.0);
	vec3 sh_spec = y0 > 1e-8 ? (l0 / PI) * (ry / (y0 * above)) : vec3(0.0);
	float t = traced ? smoothstep(params.trace_cutoff - params.trace_fade, params.trace_cutoff, r) : 1.0;
	vec3 traced_spec = vec3(0.0);
	if (t < 1.0) {
		const ivec2 org = ivec2(0, params.spec_rows);
		vec3 acc = vec3(0.0);
		float aw = 0.0;
		for (int i = 0; i < 4; i++) {
			ivec2 o = ivec2(i & 1, i >> 1);
			ivec2 bd = clamp(b0 + o, ivec2(0), params.block_size - 1);
			vec4 t0 = imageLoad(src2, bd + org);
			if (t0.a <= 0.0) {
				continue;
			}
			vec4 t1 = imageLoad(src3, bd + org);
			ivec2 pt = gather_pixel(bd);
			float zt = texelFetch(depth_buffer, pt, 0).r;
			float g = zt > 0.0 ? geometry_weight(pv, nv, view_position(pt, zt), view_normal(pt)) : 0.0;
			float bw = max((o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y), 1e-3) * g * max(1.0 - abs(t1.y - r) * 10.0, 0.0);
			acc += t0.rgb * bw;
			aw += bw;
		}
		if (aw > 1e-4) {
			traced_spec = acc / aw;
		} else {
			t = 1.0; // no reflection of this surface nearby: the SH
		}
	}
	if (occlusion) {
		imageStore(dst1, p, vec4(mix(traced_spec, sh_spec, t), 1.0));
	} else {
		// Reflections without the SH: the raster frame's own specular where no ray is traced.
		imageStore(dst1, p, vec4(t < 1.0 ? traced_spec : vec3(0.0), 1.0 - t));
	}
}

void main() {
	ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (pass.mode == 2) {
		if (any(greaterThanEqual(id, params.full_size))) {
			return;
		}
		resolve(id);
		return;
	}
	const ivec2 extent = ivec2(params.block_size.x, params.block_size.y * ((params.specular & 1u) != 0u ? 2 : 1));
	if (any(greaterThanEqual(id, extent))) {
		return;
	}
	if (id.y >= params.block_size.y) {
		id.y += params.spec_rows - params.block_size.y; // the reflection half's rows
	}
	if (pass.mode == 0) {
		temporal(id);
	} else if (pass.mode == 3) {
		anti_firefly(id);
	} else {
		spatial(id);
	}
}
