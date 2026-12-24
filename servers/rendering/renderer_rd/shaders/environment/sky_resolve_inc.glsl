// The reprojected sky (sky_reproject.glsl) between its pixels, for the next frame's resolve and for the sky draw at the TAA
// jitter: a Catmull-Rom filter from 9 bilinear taps (Jimenez, "Filmic SMAA", SIGGRAPH 2016 course; as TAA resolves do), since a
// bilinear history blurs a little more every frame.
// SKY_RESOLVE_SAMPLER: the resolve, read with a linear clamped sampler. A macro, as a sampler made of a texture and a sampler
// can't be handed to a function.
vec4 sky_resolve_sample(vec2 p_uv, ivec2 p_size) {
	vec2 tex_size = vec2(p_size);
	vec2 pos = p_uv * tex_size;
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
	vec4 c = textureLod(SKY_RESOLVE_SAMPLER, vec2(tc0.x, tc0.y), 0.0) * (w0.x * w0.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc12.x, tc0.y), 0.0) * (w12.x * w0.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc3.x, tc0.y), 0.0) * (w3.x * w0.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc0.x, tc12.y), 0.0) * (w0.x * w12.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc12.x, tc12.y), 0.0) * (w12.x * w12.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc3.x, tc12.y), 0.0) * (w3.x * w12.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc0.x, tc3.y), 0.0) * (w0.x * w3.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc12.x, tc3.y), 0.0) * (w12.x * w3.y) +
			textureLod(SKY_RESOLVE_SAMPLER, vec2(tc3.x, tc3.y), 0.0) * (w3.x * w3.y);
	// The filter's negative lobes ring beside a hard edge, and a sunlit rim is many times brighter than the sky next to it:
	// the ring went below zero there and drew the rim a black outline. Held to the range of the four pixels round the point
	// (the deringing of AMD's FSR 2 upsampling and reprojection filters).
	ivec2 i0 = ivec2(floor(pos - 0.5));
	vec4 lo = vec4(1e20);
	vec4 hi = vec4(-1e20);
	for (int i = 0; i < 4; i++) {
		vec4 v = texelFetch(SKY_RESOLVE_SAMPLER, clamp(i0 + ivec2(i & 1, i >> 1), ivec2(0), p_size - 1), 0);
		lo = min(lo, v);
		hi = max(hi, v);
	}
	return clamp(c, lo, hi);
}
