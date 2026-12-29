// Rounds a color to B10G11R11_UFLOAT with noise, so that the few steps of that format (64 between two powers of two for
// red and green, 32 for blue) don't show as bands, nor blue's rounding as a hue shift.
// See Bart Wronski, "Small float formats: R11G11B10F precision" (2017), and docs/ideas/mobile-color-format.md.
// `p_noise` is one value in [0, 1) per channel. What comes out is stored exactly, however the GPU rounds.
// All of it is highp: under `precision mediump float`, phones calculate in 16 bits, where the noise's dot product is past the
// largest number from a few hundred pixels on, and the smallest steps are 0. Both end as NaN, a black pixel.
highp vec3 float_color_dither(highp vec3 p_color, highp vec3 p_noise) {
	// In this order a NaN becomes 0. The 10-bit format couldn't hold one; here it would spread through the glow.
	highp vec3 color = min(vec3(64000.0), max(vec3(0.0), p_color));
	// The power of two at or below each channel. The smallest is that of the format's normal numbers.
	highp vec3 power = uintBitsToFloat(floatBitsToUint(max(color, vec3(0.00006103515625))) & uvec3(0x7F800000u));
	highp vec3 step_size = power * vec3(1.0 / 64.0, 1.0 / 64.0, 1.0 / 32.0);
	return floor(color / step_size + p_noise) * step_size;
}

// The noise: Iestyn's RGB dither from Portal 2, as in the material debanding.
highp vec3 float_color_dither_noise(highp vec2 p_pixel) {
	return fract(vec3(dot(vec2(171.0, 231.0), p_pixel + vec2(0.535, 8.715))) / vec3(103.0, 71.0, 97.0));
}
