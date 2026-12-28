#[vertex]

#version 450

#VERSION_DEFINES

// The first pass of a temporal upscaler on Mobile (docs/ideas/mobile-temporal-upscaling.md): how far each pixel
// moved on the screen since the last frame, from the depth and the two cameras, or as the motion vectors pass drew it
// for what moves by itself.
//
// MODE_CONVERT is a port of sgsr2_convert.fs of Snapdragon Game Super Resolution 2, two-pass fragment version
// (github.com/SnapdragonGameStudios/snapdragon-gsr, sgsr/v2; Copyright (c) 2024 Qualcomm Innovation Center, Inc.,
// BSD-3-Clause, see COPYRIGHT.txt): the motion of the nearest surface around the pixel, and how much of a depth edge
// is there. Changes for the engine: reversed depth, the input may be a part of its texture (dynamic resolution), and
// the motion of moving objects is that of the nearest pixel too, as the camera's.
//
// MODE_MOTION writes the motion alone, for upscalers with a first pass of their own (MetalFX).

void main() {
	vec2 vertex_base;
	if (gl_VertexIndex == 0) {
		vertex_base = vec2(-1.0, -1.0);
	} else if (gl_VertexIndex == 1) {
		vertex_base = vec2(-1.0, 3.0);
	} else {
		vertex_base = vec2(3.0, -1.0);
	}
	gl_Position = vec4(vertex_base, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

precision highp float;
precision highp int;

layout(set = 0, binding = 0) uniform highp sampler2D source_depth;
#ifdef USE_OBJECT_MOTION
// Where the surface was minus where it is, in UV of the view; -1 where only the camera moved.
layout(set = 0, binding = 1) uniform highp sampler2D source_motion;
#endif

#ifdef MODE_MOTION
layout(location = 0) out vec2 frag_motion; // As source_motion, for every pixel.
#else
layout(location = 0) out vec4 frag_motion_edge; // xy: where it is minus where it was, in clip space; z: the depth edge; w: how far it moved by itself, in UV.
#endif

layout(push_constant, std430) uniform Params {
	mat4 reprojection; // From UV of the view and depth to last frame's, both without jitter.
	vec2 texel_size; // 1 / the source textures' size.
	vec2 part_texel_size; // 1 / the size of the part drawn this frame.
	ivec2 part_max; // The part's last texel.
	float depth_separation; // Qualcomm's Ksep * Kfov * the part's diagonal.
	bool same_camera;
}
params;

vec2 camera_motion(vec2 p_uv, float p_depth) {
	if (params.same_camera) {
		return vec2(0.0);
	}
	vec4 previous = params.reprojection * vec4(p_uv, p_depth, 1.0);
	return previous.xy / previous.w - p_uv;
}

void main() {
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec2 uv = gl_FragCoord.xy * params.part_texel_size;

#ifdef MODE_MOTION
	vec2 motion;
#ifdef USE_OBJECT_MOTION
	motion = texelFetch(source_motion, pixel, 0).xy;
	if (motion.x <= -1.0)
#endif
	{
		motion = camera_motion(uv, texelFetch(source_depth, pixel, 0).x);
	}
	frag_motion = motion;
#else

	// Four gathers read the 4x4 pixels from (-1, -1) to (2, 2) around this one, each at the corner its four share.
	// Their order: x (-, +), y (+, +), z (+, -), w (-, -).
	vec2 corner = vec2(pixel);
	vec2 last = vec2(params.part_max);
	vec2 far_corner = min(corner + 2.0, last);
	vec4 a = textureGather(source_depth, corner * params.texel_size, 0);
	vec4 b = textureGather(source_depth, vec2(far_corner.x, corner.y) * params.texel_size, 0);
	vec4 c = textureGather(source_depth, vec2(corner.x, far_corner.y) * params.texel_size, 0);
	vec4 d = textureGather(source_depth, far_corner * params.texel_size, 0);

	// Depth is reversed: the largest is the nearest.
	float nearest_center = max(max(a.y, b.x), max(c.z, d.w));
	float a_max = max(max(a.x, a.y), max(a.z, a.w));
	float nearest = max(max(a_max, nearest_center), max(b.w, c.w)); // Of the 3x3 pixels around this one.

	float edge = 0.0;
	if (nearest_center > 1.0e-5) {
		float b_max = max(max(b.x, b.y), max(b.z, b.w));
		float c_max = max(max(c.x, c.y), max(c.z, c.w));
		float d_max = max(max(d.x, d.y), max(d.z, d.w));
		vec4 apart = abs(nearest_center - vec4(a_max, b_max, c_max, d_max)) + 1.19e-07;
		edge = 1.0 - 0.25 * dot(clamp(params.depth_separation * nearest_center / apart, 0.0, 1.0), vec4(1.0));
	}

	vec2 motion = camera_motion(uv, nearest);
	float moved = 0.0;
#ifdef USE_OBJECT_MOTION
	// The motion of that nearest pixel, so that an object's edge, blended with what is behind, moves with the object.
	ivec2 offset = ivec2(0);
	offset = a.x == nearest ? ivec2(-1, 0) : offset;
	offset = a.z == nearest ? ivec2(0, -1) : offset;
	offset = a.w == nearest ? ivec2(-1, -1) : offset;
	offset = b.x == nearest ? ivec2(1, 0) : offset;
	offset = b.w == nearest ? ivec2(1, -1) : offset;
	offset = c.z == nearest ? ivec2(0, 1) : offset;
	offset = c.w == nearest ? ivec2(-1, 1) : offset;
	offset = d.w == nearest ? ivec2(1, 1) : offset;
	offset = a.y == nearest ? ivec2(0, 0) : offset;
	vec2 object_motion = texelFetch(source_motion, clamp(pixel + offset, ivec2(0), params.part_max), 0).xy;
	if (object_motion.x > -1.0) {
		moved = length(object_motion - motion);
		motion = object_motion;
	}
#endif
	frag_motion_edge = vec4(-2.0 * motion, edge, moved);
#endif
}
