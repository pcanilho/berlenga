#[compute]

#version 450

#VERSION_DEFINES

// Which blocks of the screen no sky pixel is near (SkyRD::update_hidden_mask, rendering/environment/sky/skip_hidden),
// for next frame's reprojected half resolution pass: sky.glsl keeps those as they are on most frames. Two steps of one shader.
// find: a block shows sky where the opaque depth of any of its pixels is still the far plane (reverse Z: 0).
// spread: the block or one within params.spread of it shows sky; and how long the block's direction has been on screen,
// carried by last frame's camera as sky_reproject.glsl carries the colour, so a block is only skipped once its
// history holds as many samples as it ever would.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source; // find: the depth; spread: what find wrote
layout(set = 0, binding = 1) uniform sampler2D prev_mask; // last frame's result
layout(set = 0, binding = 2, rgba8) uniform restrict writeonly image2D dest; // r: sky near, g: frames on screen / 255

layout(push_constant, std430) uniform Params {
	vec4 to_prev_view[3]; // this frame's view space to last frame's (columns)
	vec4 projection; // as sky_reproject.glsl
	vec4 prev_projection;
	ivec2 size; // the screen's, in pixels
	ivec2 mask_size;
	uint spread; // 0: find; else the spread step's reach in blocks
	uint history_valid;
	ivec2 source_size; // the part of the source the frame was drawn in: the screen's size, less under dynamic resolution
}
params;

#define BLOCK 8

void main() {
	ivec2 b = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(b, params.mask_size))) {
		return;
	}
	if (params.spread == 0u) {
		// The source's pixels under the block, every one it touches: BLOCK a side at the screen's size.
		vec2 scale = vec2(params.source_size) / vec2(params.size);
		ivec2 from = min(ivec2(floor(vec2(b * BLOCK) * scale)), params.source_size - 1);
		ivec2 to = clamp(ivec2(ceil(vec2((b + 1) * BLOCK) * scale)), from + 1, params.source_size);
		float sky = 0.0;
		for (int y = from.y; y < to.y && sky == 0.0; y++) {
			for (int x = from.x; x < to.x; x++) {
				if (texelFetch(source, ivec2(x, y), 0).r <= 0.0) {
					sky = 1.0;
					break;
				}
			}
		}
		imageStore(dest, b, vec4(sky, 0.0, 0.0, 0.0));
		return;
	}

	float near = 0.0;
	int reach = int(params.spread);
	for (int y = -reach; y <= reach; y++) {
		for (int x = -reach; x <= reach; x++) {
			near = max(near, texelFetch(source, clamp(b + ivec2(x, y), ivec2(0), params.mask_size - 1), 0).r);
		}
	}

	float age = 0.0;
	if (params.history_valid != 0u) {
		vec2 ndc = (vec2(b) + 0.5) * float(BLOCK) / vec2(params.size) * 2.0 - 1.0;
		vec3 view = vec3((ndc.x + params.projection.x) / params.projection.y, (ndc.y + params.projection.z) / params.projection.w, -1.0);
		vec3 prev_view = mat3(params.to_prev_view[0].xyz, params.to_prev_view[1].xyz, params.to_prev_view[2].xyz) * view;
		if (prev_view.z < -1e-5) {
			vec2 prev_ndc = vec2(prev_view.x / -prev_view.z * params.prev_projection.y - params.prev_projection.x,
					prev_view.y / -prev_view.z * params.prev_projection.w - params.prev_projection.z);
			// A block at the screen's lower or right edge has its centre past it when the size is no multiple of the
			// block's: the bounds are the mask's.
			ivec2 p = ivec2(floor((prev_ndc * 0.5 + 0.5) * vec2(params.size) / float(BLOCK)));
			if (all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, params.mask_size))) {
				age = min(texelFetch(prev_mask, p, 0).g + 1.0 / 255.0, 1.0);
			}
		}
	}
	imageStore(dest, b, vec4(near, age, 0.0, 0.0));
}
