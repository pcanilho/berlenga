#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The screen sky drawn after the trace (docs/ideas/pt-sky-after-trace.md): the trace's camera rays that reached the
// sky left it out and wrote their mean throughput there as the pixel's sky weight; this adds sky x weight to the
// traced colour, before Ray Reconstruction and the rest read it. The miss shader added the same product.

layout(set = 0, binding = 0, rgba16f) uniform restrict image2D color_image;
layout(set = 0, binding = 1, rgba16f) uniform restrict readonly image2D weight_image;
layout(set = 0, binding = 2) uniform sampler2D sky_texture; // RB_TEX_RT_SKY, a colour attachment: sampled.

layout(push_constant, std430) uniform Params {
	ivec2 size;
	uint pad0;
	uint pad1;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, params.size))) {
		return;
	}
	vec3 weight = imageLoad(weight_image, pixel).rgb;
	if (all(equal(weight, vec3(0.0)))) {
		return;
	}
	vec4 color = imageLoad(color_image, pixel);
	color.rgb += weight * texelFetch(sky_texture, pixel, 0).rgb;
	imageStore(color_image, pixel, color);
}
