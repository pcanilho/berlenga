#[compute]

#version 450

#VERSION_DEFINES

// Berlenga: HUD-less colour and UI colour + alpha for DLSS Frame Generation (see effects/frame_generation_ui.h).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The presented render target. SDR: RGBA8 UNORM holding display-encoded values, which the 2D canvas blends in.
// HDR (OUTPUT_PQ): RGBA16F linear (HDR 2D), presented through an HDR10 swap chain; the HUD-less and UI buffers must
// then hold PQ code values like the back buffer (Streamline DLSS-G guide, buffer table and section 11.0), so the
// linear frame is kept in `scene` at capture and both are encoded at extract, the way blit.glsl encodes the screen.
#ifdef OUTPUT_PQ
layout(rgba16f, set = 0, binding = 0) uniform restrict image2D frame;
#ifdef MODE_CAPTURE
layout(rgba16f, set = 1, binding = 0) uniform restrict writeonly image2D scene_out;
#else
layout(rgba16f, set = 1, binding = 0) uniform restrict readonly image2D scene_in;
layout(rgba8, set = 2, binding = 0) uniform restrict writeonly image2D ui;
layout(rgb10_a2, set = 3, binding = 0) uniform restrict writeonly image2D hudless;
#endif
#else
layout(rgba8, set = 0, binding = 0) uniform restrict image2D frame;
#ifdef MODE_CAPTURE
layout(rgba8, set = 1, binding = 0) uniform restrict writeonly image2D hudless;
#else
layout(rgba8, set = 1, binding = 0) uniform restrict readonly image2D hudless;
layout(rgba8, set = 2, binding = 0) uniform restrict writeonly image2D ui;
#endif
#endif

layout(push_constant, std430) uniform Params {
	ivec2 size;
	// OUTPUT_PQ only: the screen's Window.output_max_linear_value and reference luminance / 10000 cd/m2.
	float output_max_value;
	float reference_multiplier;
}
params;

#ifdef OUTPUT_PQ
// Keep in sync with REC709_TO_REC2020 and linear_to_pq() in blit.glsl (ITU-R BT.2087-0, BT.2100-2 table 4).
vec3 encode_pq(vec3 linear_rec709) {
	const mat3 REC709_TO_REC2020 = mat3(
			vec3(0.627403896, 0.069097289, 0.016391439),
			vec3(0.329283039, 0.919540395, 0.088013308),
			vec3(0.043313066, 0.011362316, 0.895595253));
	const float m1 = 2610.0 / 16384.0;
	const float m2 = 2523.0 / 4096.0 * 128.0;
	const float c1 = 3424.0 / 4096.0;
	const float c2 = 2413.0 / 4096.0 * 32.0;
	const float c3 = 2392.0 / 4096.0 * 32.0;
	vec3 y = REC709_TO_REC2020 * (clamp(linear_rec709, vec3(0.0), vec3(params.output_max_value)) * params.reference_multiplier);
	vec3 ym = pow(max(y, vec3(0.0)), vec3(m1));
	return pow((c1 + c2 * ym) / (1.0 + c3 * ym), vec3(m2));
}
#endif

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.size))) {
		return;
	}

	vec4 color = imageLoad(frame, pos);
#ifdef MODE_CAPTURE
	// The frame before any UI. Its alpha is kept in the HUD-less copy (to restore it), and cleared in the frame
	// so that the canvas leaves the UI's coverage there.
#ifdef OUTPUT_PQ
	imageStore(scene_out, pos, color);
#else
	imageStore(hudless, pos, color);
#endif
	imageStore(frame, pos, vec4(color.rgb, 0.0));
#else
#ifdef OUTPUT_PQ
	vec4 scene = imageLoad(scene_in, pos);
	// The rule below holds in the back buffer's encoding, so both sides are encoded first: recomposing gives the
	// presented PQ value exactly, as the SDR path does with display-encoded values.
	vec3 scene_display = encode_pq(scene.rgb);
	vec3 frame_display = encode_pq(color.rgb);
	imageStore(hudless, pos, vec4(scene_display, 1.0));
#else
	vec4 scene = imageLoad(hudless, pos);
	vec3 scene_display = scene.rgb;
	vec3 frame_display = color.rgb;
#endif
	float ui_alpha = clamp(color.a, 0.0, 1.0);
	// Streamline's rule: final.rgb = ui.rgb + (1 - ui.a) * hudless.rgb, ui.rgb premultiplied by ui.a.
	vec3 ui_color = clamp(frame_display - (1.0 - ui_alpha) * scene_display, vec3(0.0), vec3(1.0));
	imageStore(ui, pos, vec4(ui_color, ui_alpha));
	// The alpha the canvas would have left over the frame's own alpha (over operator).
	imageStore(frame, pos, vec4(color.rgb, ui_alpha + (1.0 - ui_alpha) * scene.a));
#endif
}
