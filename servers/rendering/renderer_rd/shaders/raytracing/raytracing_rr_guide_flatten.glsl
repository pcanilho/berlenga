#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// Fades Ray Reconstruction's diffuse albedo guide toward grey where one pixel covers more than a leaf
// (rendering/pathtracing/rr_albedo_guide_flatten; NVIDIA's RTX Mega Geometry forest demo,
// raytrace_beauty_gi.rgen.glsl, docs/ideas/mega-geometry-forest.md item 17). RR divides the traced colour by
// this guide, filters, and multiplies back; sub-pixel foliage lands on another leaf, twig or gap every frame, so
// the divisor flickers and RR answers with soft blotches in shaded canopy. The fade ramps with the pixel's world
// footprint (2 to 15 cm, as the demo), so pixels that resolve the foliage keep the true guide. Runs after the
// trace and before RR, so every path that wrote the guide (hits, peels, mirrors, raster first hits) is covered.

layout(set = 0, binding = 0, rgba16f) uniform restrict image2D diffuse_albedo_image;
layout(set = 0, binding = 1, r32f) uniform restrict readonly image2D depth_image;

layout(push_constant, std430) uniform Params {
	mat4 inv_projection; // Inverse of the trace's projection (Vulkan depth correction, jitter): NDC to view space.
	ivec2 size;
	float strength; // Grey share at full fade (the demo's 0.5).
	float pixel_angle; // Footprint per metre of view distance: 2 tan(fovy / 2) / height; 0 for an orthogonal camera.
	float pixel_width; // Footprint of an orthogonal camera's pixel, metres; 0 for a perspective one.
	float pad0;
	float pad1;
	float pad2;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, params.size))) {
		return;
	}
	float depth = imageLoad(depth_image, pixel).r;
	if (depth <= 0.0) {
		return; // Sky (reverse Z far plane): its guide is the sky's own.
	}
	vec2 ndc = (vec2(pixel) + 0.5) / vec2(params.size) * 2.0 - 1.0;
	vec4 view = params.inv_projection * vec4(ndc, depth, 1.0);
	float distance = length(view.xyz / view.w);
	float footprint = params.pixel_width + distance * params.pixel_angle;
	float fade = params.strength * smoothstep(0.02, 0.15, footprint);
	if (fade <= 0.0) {
		return;
	}
	vec4 guide = imageLoad(diffuse_albedo_image, pixel);
	guide.rgb = mix(guide.rgb, vec3(0.5), fade);
	imageStore(diffuse_albedo_image, pixel, guide);
}
