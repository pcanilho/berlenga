#[compute]

#version 450

#VERSION_DEFINES

// The ray-traced GI tier's denoise and resolve (docs/ideas/raster-selective-rt-tier.md), after the gather
// (scene_raytracing_raygen.glsl, RT_HYBRID_GI) wrote one raw sample per block: its incoming radiance, world direction
// and first hit distance. Three modes, as idTech8's GI (Sousa, SIGGRAPH 2025 Advances) and AC Shadows' (Leblanc and
// Conte, SIGGRAPH 2025 Advances) run them:
//  0 temporal: the sample becomes L1 spherical harmonics of the incoming radiance (RGB L0, luma L1, as AC Shadows'
//    YCoCg SH keeps colour in L0 and direction in luma), weighed by 1 / pdf of its cosine draw, and blends into the
//    history reprojected by position (rejected where the reprojected depth disagrees).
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
#define SH_Y00 0.282095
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

void temporal(ivec2 b) {
	ivec2 p = gather_pixel(b);
	float z = texelFetch(depth_buffer, p, 0).r;
	vec4 raw0 = imageLoad(src0, b);
	vec4 raw1 = imageLoad(src1, b);
	if (z <= 0.0 || raw0.a < 0.5) {
		imageStore(dst0, b, vec4(0.0));
		imageStore(dst1, b, vec4(0.0));
		return;
	}
	vec3 pv = view_position(p, z);
	vec3 nw = normalize(mat3(params.inv_view) * view_normal(p));

	// The sample as SH: L_lm = L Y_lm(w) / pdf(w), pdf = cos / pi. A grazing draw is capped at cos 0.1 (its weight at
	// 10 pi): unbiased where the irradiance is read along the gather normal, as the L0 term's mean over cosine draws
	// returns there, with a small bias kept out of fireflies.
	float c = max(dot(raw1.xyz, nw), 0.1);
	float w = PI / c;
	vec3 s0 = raw0.rgb * (SH_Y00 * w);
	vec3 s1 = raw1.xyz * (luma(raw0.rgb) * SH_Y1 * w);

	vec4 h0 = vec4(0.0);
	vec4 h1 = vec4(0.0);
	float hw = 0.0;
	if (params.history_valid != 0u) {
		vec3 pp = (params.cur_to_prev_view * vec4(pv, 1.0)).xyz;
		vec4 clip = params.prev_projection * vec4(pp, 1.0);
		float dist_prev = length(pp);
		if (clip.w > 0.0) {
			vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
			vec2 bq = uv * vec2(params.full_size) / float(params.block) - 0.5;
			ivec2 b0 = ivec2(floor(bq));
			vec2 f = bq - vec2(b0);
			for (int i = 0; i < 4; i++) {
				ivec2 o = ivec2(i & 1, i >> 1);
				ivec2 bt = b0 + o;
				if (any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.block_size))) {
					continue;
				}
				vec4 t0 = imageLoad(src2, bt);
				vec4 t1 = imageLoad(src3, bt);
				// History holds where its block's surface stood from the last camera (w): a disocclusion or another
				// surface fails the test.
				if (t0.a <= 0.0 || abs(t1.w - dist_prev) > 0.08 * dist_prev + 0.05) {
					continue;
				}
				float bw = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y);
				h0 += t0 * bw;
				h1 += t1 * bw;
				hw += bw;
			}
		}
	}
	float len = 0.0;
	if (hw > 1e-3) {
		h0 /= hw;
		h1 /= hw;
		len = h0.a;
	}
	float n = min(len + 1.0, float(max(params.max_frames, 1u)));
	float a = 1.0 / n;
	vec3 o0 = hw > 1e-3 ? mix(h0.rgb, s0, a) : s0;
	vec3 o1 = hw > 1e-3 ? mix(h1.xyz, s1, a) : s1;
	imageStore(dst0, b, vec4(clamp(o0, vec3(0.0), vec3(HALF_MAX)), n));
	imageStore(dst1, b, vec4(clamp(o1, vec3(-HALF_MAX), vec3(HALF_MAX)), length(pv)));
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
	ivec2 p = gather_pixel(b);
	vec3 pc = view_position(p, texelFetch(depth_buffer, p, 0).r);
	vec3 nc = view_normal(p);
	float lo = 1e30;
	float hi = -1.0;
	for (int i = 0; i < 9; i++) {
		ivec2 bt = b + ivec2(i % 3 - 1, i / 3 - 1);
		if (i == 4 || any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.block_size))) {
			continue;
		}
		vec4 t0 = imageLoad(src0, bt);
		ivec2 pt = gather_pixel(bt);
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
		c1.xyz *= k;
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
	ivec2 p = gather_pixel(b);
	vec3 pc = view_position(p, texelFetch(depth_buffer, p, 0).r);
	vec3 nc = view_normal(p);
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
		if (any(lessThan(bt, ivec2(0))) || any(greaterThanEqual(bt, params.block_size))) {
			continue;
		}
		vec4 t0 = imageLoad(src0, bt);
		if (t0.a <= 0.0) {
			continue;
		}
		ivec2 pt = gather_pixel(bt);
		float zt = texelFetch(depth_buffer, pt, 0).r;
		if (zt <= 0.0) {
			continue;
		}
		float g = exp(-float(i * i) / 8.0) * geometry_weight(pc, nc, view_position(pt, zt), view_normal(pt));
		a0.rgb += t0.rgb * g;
		a1 += imageLoad(src1, bt).xyz * g;
		aw += g;
	}
	imageStore(dst0, b, vec4(a0.rgb / aw, c0.a));
	imageStore(dst1, b, vec4(a1 / aw, c1.w));
}

void resolve(ivec2 p) {
	float z = texelFetch(depth_buffer, p, 0).r;
	if (z <= 0.0) {
		imageStore(dst0, p, vec4(0.0));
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
	vec3 l1_any = vec3(0.0);
	float wany = 0.0;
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
		float g = zt > 0.0 ? geometry_weight(pv, nv, view_position(pt, zt), view_normal(pt)) : 0.0;
		l0 += t0.rgb * (bw * g);
		l1 += t1 * (bw * g);
		wsum += bw * g;
		l0_any += t0.rgb * bw;
		l1_any += t1 * bw;
		wany += bw;
	}
	if (wany <= 0.0) {
		imageStore(dst0, p, vec4(0.0));
		return;
	}
	// No neighbour on this surface (a thin edge): the plain bilinear mean rather than nothing.
	if (wsum > 1e-4) {
		l0 /= wsum;
		l1 /= wsum;
	} else {
		l0 = l0_any / wany;
		l1 = l1_any / wany;
	}
	// Irradiance from L1 SH (Ramamoorthi and Hanrahan 2001: A0 = pi, A1 = 2 pi / 3) along the pixel's own normal, the
	// colour of the L0 term scaled by the luma's directional response. Raster ambient light is irradiance / pi.
	vec3 nw = normalize(mat3(params.inv_view) * nv);
	float y0 = PI * SH_Y00 * luma(l0);
	float ey = max(y0 + (2.0 * PI / 3.0) * SH_Y1 * dot(l1, nw), 0.0);
	vec3 e = y0 > 1e-8 ? (PI * SH_Y00 * l0) * (ey / y0) : vec3(0.0);
	imageStore(dst0, p, vec4(e / PI, 1.0));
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
	if (any(greaterThanEqual(id, params.block_size))) {
		return;
	}
	if (pass.mode == 0) {
		temporal(id);
	} else if (pass.mode == 3) {
		anti_firefly(id);
	} else {
		spatial(id);
	}
}
