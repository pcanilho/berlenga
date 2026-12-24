#[vertex]

#version 450

#VERSION_DEFINES

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex
#endif // USE_MULTIVIEW

#define FLAG_FLIP_Y (1 << 0)
#define FLAG_USE_SECTION (1 << 1)
#define FLAG_FORCE_LUMINANCE (1 << 2)
#define FLAG_ALPHA_TO_ZERO (1 << 3)
#define FLAG_SRGB (1 << 4)
#define FLAG_ALPHA_TO_ONE (1 << 5)
#define FLAG_LINEAR (1 << 6)
#define FLAG_NORMAL (1 << 7)
#define FLAG_USE_SRC_SECTION (1 << 8)

#ifdef USE_MULTIVIEW
layout(location = 0) out vec3 uv_interp;
#else
layout(location = 0) out vec2 uv_interp;
#endif

layout(push_constant, std430) uniform Params {
	vec4 section;
	vec2 pixel_size;
	float luminance_multiplier;
	uint flags;

	vec4 color;
}
params;

void main() {
	vec2 base_arr[4] = vec2[](vec2(0.0, 0.0), vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0));
	uv_interp.xy = base_arr[gl_VertexIndex];
#ifdef USE_MULTIVIEW
	uv_interp.z = ViewIndex;
#endif
	vec2 vpos = uv_interp.xy;
	if (bool(params.flags & FLAG_USE_SECTION)) {
		vpos = params.section.xy + vpos * params.section.zw;
	}

	gl_Position = vec4(vpos * 2.0 - 1.0, 0.0, 1.0);

	if (bool(params.flags & FLAG_FLIP_Y)) {
		uv_interp.y = 1.0 - uv_interp.y;
	}

	if (bool(params.flags & FLAG_USE_SRC_SECTION)) {
		uv_interp.xy = params.section.xy + uv_interp.xy * params.section.zw;
	}
}

#[fragment]

#version 450

#VERSION_DEFINES

#define FLAG_FLIP_Y (1 << 0)
#define FLAG_USE_SECTION (1 << 1)
#define FLAG_FORCE_LUMINANCE (1 << 2)
#define FLAG_ALPHA_TO_ZERO (1 << 3)
#define FLAG_SRGB (1 << 4)
#define FLAG_ALPHA_TO_ONE (1 << 5)
#define FLAG_LINEAR (1 << 6)
#define FLAG_NORMAL (1 << 7)
#define FLAG_USE_SRC_SECTION (1 << 8)
#define FLAG_DEPTH_PLANES (1 << 9)
#define FLAG_MODE_SHIFT 28
#define FLAG_MODE_MASK 0xF
#define FLAG_MODE_LOG_LUMINANCE 1
#define FLAG_MODE_ALPHA_TO_LUMINANCE 2

layout(push_constant, std430) uniform Params {
	vec4 section;
	vec2 pixel_size;
	float luminance_multiplier;
	uint flags;

	vec4 color;
}
params;

#ifdef MODE_COPY_DEPTH
layout(location = 0) in vec2 uv_interp;
layout(set = 0, binding = 0) uniform sampler2D source_depth;
#else /* !MODE_COPY_DEPTH */
#ifndef MODE_SET_COLOR
#ifdef USE_MULTIVIEW
layout(location = 0) in vec3 uv_interp;
#else
layout(location = 0) in vec2 uv_interp;
#endif

#ifdef USE_MULTIVIEW
layout(set = 0, binding = 0) uniform sampler2DArray source_color;
#ifdef MODE_TWO_SOURCES
layout(set = 1, binding = 0) uniform sampler2DArray source_depth;
layout(location = 1) out float depth;
#endif /* MODE_TWO_SOURCES */
#else /* USE_MULTIVIEW */
layout(set = 0, binding = 0) uniform sampler2D source_color;
#ifdef MODE_TWO_SOURCES
layout(set = 1, binding = 0) uniform sampler2D source_color2;
#endif /* MODE_TWO_SOURCES */
#endif /* USE_MULTIVIEW */
#endif /* !SET_COLOR */

layout(location = 0) out vec4 frag_color;
#endif /* MODE_COPY_DEPTH */

vec3 linear_to_srgb(vec3 color) {
	const vec3 a = vec3(0.055f);
	return mix((vec3(1.0f) + a) * pow(color.rgb, vec3(1.0f / 2.4f)) - a, 12.92f * color.rgb, lessThan(color.rgb, vec3(0.0031308f)));
}

vec3 srgb_to_linear(vec3 color) {
	return mix(pow((color.rgb + vec3(0.055)) * (1.0 / (1.0 + 0.055)), vec3(2.4)), color.rgb * (1.0 / 12.92), lessThan(color.rgb, vec3(0.04045)));
}

#ifdef MODE_COPY_DEPTH
// How much the depth changes over a texel along p_step, where the texel lies on a surface that goes on to one of its
// sides: device depth is linear across a plane, so the two texels on that side foretell this one (Y. Wu, "Accurate normal
// reconstruction from depth buffer", 2021). 0 where neither side does: the edge of something, or a thing a texel thin.
float depth_slope(ivec2 p_pos, ivec2 p_step, float p_depth, ivec2 p_min, ivec2 p_max) {
	float l1 = texelFetch(source_depth, clamp(p_pos - p_step, p_min, p_max), 0).r;
	float l2 = texelFetch(source_depth, clamp(p_pos - p_step * 2, p_min, p_max), 0).r;
	float r1 = texelFetch(source_depth, clamp(p_pos + p_step, p_min, p_max), 0).r;
	float r2 = texelFetch(source_depth, clamp(p_pos + p_step * 2, p_min, p_max), 0).r;
	vec2 off = abs(vec2(2.0 * l1 - l2, 2.0 * r1 - r2) - p_depth);
	// A side past the picture's edge foretells nothing: its texels are the edge's own again.
	off.x = any(lessThan(p_pos - p_step * 2, p_min)) ? 1e10 : off.x;
	off.y = any(greaterThan(p_pos + p_step * 2, p_max)) ? 1e10 : off.y;
	float slope = off.x < off.y ? p_depth - l1 : r1 - p_depth;
	return min(off.x, off.y) <= 0.25 * abs(slope) ? slope : 0.0;
}

// The depth between the texel centres, on the surface the nearest texel shows: nearest alone makes steps a texel wide of
// a sloping one, and what lies on it is cut into stripes. params.color.xy: the source's jitter, in UV.
float depth_on_surface(vec2 p_uv) {
	vec2 size = vec2(textureSize(source_depth, 0));
	// Only the part rendered this frame: past it lies an older frame's depth.
	vec4 section = bool(params.flags & FLAG_USE_SRC_SECTION) ? params.section : vec4(0.0, 0.0, 1.0, 1.0);
	ivec2 first = ivec2(round(section.xy * size));
	ivec2 last = ivec2(round((section.xy + section.zw) * size)) - 1;
	vec2 at = (p_uv + params.color.xy) * size - 0.5;
	ivec2 pos = clamp(ivec2(round(at)), first, last);
	float depth = texelFetch(source_depth, pos, 0).r;
	if (depth <= 0.0) {
		return depth; // the sky
	}
	vec2 between = clamp(at - vec2(pos), vec2(-0.5), vec2(0.5));
	depth += depth_slope(pos, ivec2(1, 0), depth, first, last) * between.x;
	depth += depth_slope(pos, ivec2(0, 1), depth, first, last) * between.y;
	return clamp(depth, 0.0, 1.0);
}
#endif // MODE_COPY_DEPTH

void main() {
#if defined(MODE_COPY_DEPTH)
	gl_FragDepth = bool(params.flags & FLAG_DEPTH_PLANES) ? depth_on_surface(uv_interp) : textureLod(source_depth, uv_interp, 0.0).r;
	return;
#elif defined(MODE_SET_COLOR)
	frag_color = params.color;
#elif defined(MODE_LAYER_OVER)
	// A refraction front layer as scene_forward_clustered.glsl keeps it: the colour times -(alpha + 0.75) and that, the colour
	// negated where it is marked. Several draws in one texel can't be told apart again: it is left out.
	vec4 layer = texelFetch(source_color, ivec2(gl_FragCoord.xy), 0);
	if (!(layer.a < 0.0 && layer.a > -1.9)) {
		discard;
	}
	float alpha = max(-layer.a - 0.75, 0.0);
	frag_color = vec4(abs(layer.rgb / layer.a) * alpha, alpha);
#elif defined(MODE_TIMING_HEATMAP)
	float ticks = textureLod(source_color, uv_interp, 0.0).r;
	float heat = smoothstep(0.0, params.color.x, ticks);
	// Green (fast) -> cyan -> purple (slow), with constant overlay opacity.
	vec3 tint = heat < 0.5 ? mix(vec3(0.1, 0.9, 0.2), vec3(0.1, 0.7, 0.9), heat * 2.0)
						   : mix(vec3(0.1, 0.7, 0.9), vec3(0.8, 0.1, 1.0), heat * 2.0 - 1.0);
	if (bool(params.flags & FLAG_LINEAR)) {
		tint = srgb_to_linear(tint);
	}
	frag_color = vec4(tint, params.color.y);
#else

#ifdef USE_MULTIVIEW
	vec3 uv = uv_interp;
#else
	vec2 uv = uv_interp;
#endif

#ifdef MODE_PANORAMA_TO_DP
	// Note, multiview and panorama should not be mixed at this time

	//obtain normal from dual paraboloid uv
#define M_PI 3.14159265359

	float side;
	uv.y = modf(uv.y * 2.0, side);
	side = side * 2.0 - 1.0;
	vec3 normal = vec3(uv * 2.0 - 1.0, 0.0);
	normal.z = 0.5 - 0.5 * ((normal.x * normal.x) + (normal.y * normal.y));
	normal *= -side;
	normal = normalize(normal);

	//now convert normal to panorama uv

	vec2 st = vec2(atan(normal.x, normal.z), acos(normal.y));

	if (st.x < 0.0) {
		st.x += M_PI * 2.0;
	}

	uv = st / vec2(M_PI * 2.0, M_PI);

	if (side < 0.0) {
		//uv.y = 1.0 - uv.y;
		uv = 1.0 - uv;
	}
#endif /* MODE_PANORAMA_TO_DP */

#ifdef USE_MULTIVIEW
	vec4 color = textureLod(source_color, uv, 0.0);
#ifdef MODE_TWO_SOURCES
	// In multiview our 2nd input will be our depth map
	depth = textureLod(source_depth, uv, 0.0).r;
#endif /* MODE_TWO_SOURCES */

#else /* USE_MULTIVIEW */
	vec4 color = textureLod(source_color, uv, 0.0);
#ifdef MODE_TWO_SOURCES
	color += textureLod(source_color2, uv, 0.0);
#endif /* MODE_TWO_SOURCES */
#endif /* USE_MULTIVIEW */

	uint flag_mode = (params.flags >> FLAG_MODE_SHIFT) & FLAG_MODE_MASK;

	if (flag_mode == FLAG_MODE_ALPHA_TO_LUMINANCE) {
		color.rgb = vec3(color.a);
	} else if (bool(params.flags & FLAG_FORCE_LUMINANCE)) {
		color.rgb = vec3(max(max(color.r, color.g), color.b));
	}
	if (bool(params.flags & FLAG_ALPHA_TO_ZERO)) {
		color.rgb *= color.a;
	}
	if (bool(params.flags & FLAG_SRGB)) {
		color.rgb = linear_to_srgb(color.rgb);
		color.rgb = clamp(color.rgb, vec3(0.0), vec3(1.0));
	}
	if (bool(params.flags & FLAG_ALPHA_TO_ONE)) {
		color.a = 1.0;
	}
	if (bool(params.flags & FLAG_LINEAR)) {
		color.rgb = srgb_to_linear(color.rgb);
	}
	if (bool(params.flags & FLAG_NORMAL)) {
		color.rgb = normalize(color.rgb * 2.0 - 1.0) * 0.5 + 0.5;
	}
	if (flag_mode == FLAG_MODE_LOG_LUMINANCE) {
		color.rgb = vec3(log2(1.0 + max(color.r, 0.0) * 1023.0) / 10.0);
	}

	frag_color = color / params.luminance_multiplier;
#endif // MODE_SET_COLOR
}
