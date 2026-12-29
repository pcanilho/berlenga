#[vertex]

#version 450

#VERSION_DEFINES

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
layout(location = 0) flat out int view_index;
#endif

void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
#ifdef USE_MULTIVIEW
	view_index = gl_ViewIndex;
#endif
}

#[fragment]

#version 450

#VERSION_DEFINES

// Blended surfaces at half the pixels each way (docs/ideas/half-resolution-blended.md), after "High-Speed, Off-Screen
// Particles" (Cantlay, GPU Gems 3, chapter 23). Depth here is reverse Z: the nearest is the largest.

#ifdef USE_MULTIVIEW
layout(location = 0) flat in int view_index;
#define SAMPLER sampler2DArray
#define UV(m_uv) vec3(m_uv, view_index)
#define TEXEL(m_texel) ivec3(m_texel, view_index)
#else
#define SAMPLER sampler2D
#define UV(m_uv) m_uv
#define TEXEL(m_texel) m_texel
#endif

layout(set = 0, binding = 0) uniform highp SAMPLER source_depth;

layout(push_constant, std430) uniform Params {
	highp vec2 scale; // MODE_DEPTH: a half-size pixel to the depth's UV. MODE_BLEND: a pixel to a half-size one.
	highp vec2 half_size; // drawn
	highp vec2 half_pixel; // of the half-size textures, in UV
	uint float_color_dither;
	highp float orthographic_scale; // 0 in perspective
}
params;

#ifdef MODE_DEPTH

// Of the four pixels a half-size one stands for, the nearest depth and the farthest take turns in a checkerboard, so that
// both sides of an edge have one close by.
void main() {
	highp vec4 d = textureGather(source_depth, UV(gl_FragCoord.xy * params.scale));
	ivec2 p = ivec2(gl_FragCoord.xy);
	bool nearest = ((p.x + p.y) & 1) == 0;
	gl_FragDepth = nearest ? max(max(d.x, d.y), max(d.z, d.w)) : min(min(d.x, d.y), min(d.z, d.w));
}

#endif // MODE_DEPTH

#ifdef MODE_BLEND

#include "../float_color_dither_inc.glsl"

layout(set = 0, binding = 1) uniform highp SAMPLER half_depth;
layout(set = 0, binding = 2) uniform SAMPLER half_color;

layout(location = 0) out vec4 frag_color;

const float SAME_SURFACE = 0.05; // of the distance

// Of the four half-size pixels around this one, those at its own depth (a joint bilateral upsample, Kopf et al. 2007), or
// the one nearest to it where there is none (Jansen and Bavoil, "Fast rendering of opacity-mapped particles using
// DirectX 11 tessellation and mixed resolutions", 2011). Away from edges that is one filtered read.
void main() {
	highp vec2 at = clamp(gl_FragCoord.xy * params.scale, vec2(0.5), params.half_size - 0.5);
	vec4 color = textureLod(half_color, UV(at * params.half_pixel), 0.0);
	if (all(equal(color, vec4(0.0)))) {
		frag_color = vec4(0.0); // None of the four holds anything: most of the picture.
		return;
	}

	highp vec2 base = clamp(floor(at - 0.5), vec2(0.0), max(params.half_size - 2.0, vec2(0.0))); // All four within the picture.
	highp vec4 d = textureGather(half_depth, UV((base + 1.0) * params.half_pixel)); // Counterclockwise from the bottom left.
	highp float depth = texelFetch(source_depth, TEXEL(ivec2(gl_FragCoord.xy)), 0).r;
	// In perspective depth falls with the distance: a share of one is that share of the other.
	highp vec4 gap = abs(d - depth);
	gap = params.orthographic_scale > 0.0 ? gap * params.orthographic_scale : gap / max(max(d, vec4(depth)), vec4(1e-7));
	bvec4 same = lessThan(gap, vec4(SAME_SURFACE));
	if (!all(same)) {
		ivec2 texel = ivec2(base);
		vec4 c0 = texelFetch(half_color, TEXEL(texel + ivec2(0, 1)), 0);
		vec4 c1 = texelFetch(half_color, TEXEL(texel + ivec2(1, 1)), 0);
		vec4 c2 = texelFetch(half_color, TEXEL(texel + ivec2(1, 0)), 0);
		vec4 c3 = texelFetch(half_color, TEXEL(texel), 0);
		vec4 weight;
		if (any(same)) {
			vec2 w = at - 0.5 - base;
			weight = (vec4((1.0 - w.x) * w.y, w.x * w.y, w.x * (1.0 - w.y), (1.0 - w.x) * (1.0 - w.y)) + 1e-4) * vec4(same);
			weight /= dot(weight, vec4(1.0));
		} else {
			highp float least = min(min(gap.x, gap.y), min(gap.z, gap.w));
			weight = vec4(lessThanEqual(gap, vec4(least)));
			weight /= dot(weight, vec4(1.0));
		}
		color = c0 * weight.x + c1 * weight.y + c2 * weight.z + c3 * weight.w;
	}
	if (params.float_color_dither != 0) {
		color.rgb = float_color_dither(color.rgb, float_color_dither_noise(gl_FragCoord.xy));
	}
	frag_color = color;
}

#endif // MODE_BLEND
