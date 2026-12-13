#[compute]

#version 450

#VERSION_DEFINES

// Berlenga: HUD-less colour and UI colour + alpha for DLSS Frame Generation (see effects/frame_generation_ui.h).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The presented render target: RGBA8 UNORM holding display-encoded values, which the 2D canvas blends in.
layout(rgba8, set = 0, binding = 0) uniform restrict image2D frame;

#ifdef MODE_CAPTURE
layout(rgba8, set = 1, binding = 0) uniform restrict writeonly image2D hudless;
#else
layout(rgba8, set = 1, binding = 0) uniform restrict readonly image2D hudless;
layout(rgba8, set = 2, binding = 0) uniform restrict writeonly image2D ui;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 size;
	ivec2 pad;
}
params;

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.size))) {
		return;
	}
	vec4 color = imageLoad(frame, pos);

#ifdef MODE_CAPTURE
	// The frame before any UI. Its alpha is kept in the HUD-less copy (to restore it), and cleared in the frame
	// so that the canvas leaves the UI's coverage there.
	imageStore(hudless, pos, color);
	imageStore(frame, pos, vec4(color.rgb, 0.0));
#else
	vec4 scene = imageLoad(hudless, pos);
	float ui_alpha = clamp(color.a, 0.0, 1.0);
	// Streamline's rule: final.rgb = ui.rgb + (1 - ui.a) * hudless.rgb, ui.rgb premultiplied by ui.a.
	vec3 ui_color = clamp(color.rgb - (1.0 - ui_alpha) * scene.rgb, vec3(0.0), vec3(1.0));
	imageStore(ui, pos, vec4(ui_color, ui_alpha));
	// The alpha the canvas would have left over the frame's own alpha (over operator).
	imageStore(frame, pos, vec4(color.rgb, ui_alpha + (1.0 - ui_alpha) * scene.a));
#endif
}
