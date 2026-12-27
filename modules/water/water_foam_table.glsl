#[compute]
#version 450

// The table wf_structure() reads on the Mobile renderer (water_foam_table.h): the pattern itself, by the same text
// (WATER_FOAM_SHARED_GLSL takes the place of the line below), then each mip level from the one above.

//WATER_FOAM_SHARED

layout(local_size_x = 8, local_size_y = 8) in;

#ifndef MODE_PATTERN
layout(set = 0, binding = 2) uniform sampler2DArray source;
#endif
layout(set = 0, binding = 3, rgba8) uniform restrict writeonly image2DArray dest;

#ifdef MODE_PATTERN
#define CELLS 15.36 // WF_TABLE_CELLS
#define DETAIL 1.5 // foam_detail_scale's default: it sets the bubbles' size against the holes'
#define SEAM 1.0

vec4 pattern(vec2 q, int layer, float texel) {
	vec2 p = vec2(q.x * 1.5, q.y) / DETAIL;
	vec4 r;
	for (int i = 0; i < 4; i++) {
		float level = float(layer * 3 + i) / 9.0;
		r[i] = wf_structure(p, level * level, texel / DETAIL, vec2(1.0, 0.0), 0.5, DETAIL, 1.0);
	}
	return r;
}
#endif

void main() {
	ivec3 at = ivec3(gl_GlobalInvocationID);
	ivec2 size = imageSize(dest).xy;
	if (any(greaterThanEqual(at.xy, size))) {
		return;
	}
	vec2 uv = (vec2(at.xy) + 0.5) / vec2(size);
#ifdef MODE_PATTERN
	vec2 q = uv * CELLS;
	float texel = CELLS / float(size.x);
	vec4 r = pattern(q, at.z, texel);
	// The last cell fades into what lies before the first, so the table repeats without a seam.
	vec2 s = smoothstep(vec2(CELLS - SEAM), vec2(CELLS), q);
	if (s.x > 0.0) {
		r = mix(r, pattern(q - vec2(CELLS, 0.0), at.z, texel), s.x);
	}
	if (s.y > 0.0) {
		vec4 o = pattern(q - vec2(0.0, CELLS), at.z, texel);
		if (s.x > 0.0) {
			o = mix(o, pattern(q - CELLS, at.z, texel), s.x);
		}
		r = mix(r, o, s.y);
	}
#else
	vec4 r = textureLod(source, vec3(uv, float(at.z)), 0.0); // between four texels: their mean
#endif
	imageStore(dest, at, r);
}
