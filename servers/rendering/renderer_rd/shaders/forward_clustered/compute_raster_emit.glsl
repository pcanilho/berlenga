#[vertex]

#version 450

#VERSION_DEFINES

// Lays what scene_compute_raster.glsl drew into the pass, in its draw list: MODE_DEPTH, one full-screen triangle that
// writes the depth buffer's pixels; MODE_BIG, the triangles too large for compute, from their clip positions. With
// MODE_VISIBILITY, the camera's prepass, both write the visibility IDs beside the depth.

layout(push_constant, std430) uniform Params {
	ivec2 origin; // The pass's rectangle in the framebuffer.
	ivec2 size;
	uint view_records; // Whether the views' rectangles hold (ShadowViews).
	uint depth_offset; // The pass's first word of the depth buffer.
	uint pad1;
	uint thin_casters; // MODE_VISIBILITY: 0 every pixel, 1 all but thin casters', 2 only theirs.
}
params;

#ifdef MODE_BIG

struct RasterBig {
	vec4 clip[3];
	uvec4 view; // x: 1 + the view (0: none), y: the record's fade, the draw's RASTER_FLAG_* from bit 8, z: MODE_VISIBILITY, the pixel's low 32 bits
};

layout(set = 0, binding = 0, std430) restrict readonly buffer RasterBigList {
	uint header[8];
	RasterBig triangles[];
}
big;

#ifdef MODE_VISIBILITY
layout(location = 2) out flat uint name_interp;
#endif

layout(set = 0, binding = 1, std430) restrict readonly buffer ShadowViewRects {
	uvec4 records;
	vec4 rect[128];
	vec4 origin[128];
}
shadow_views;

layout(location = 0) out flat uint fade_interp;
layout(location = 1) out flat vec2 origin_interp;
out float gl_ClipDistance[4];

#define RASTER_FLAG_CULL_BACK 1u
#define RASTER_FLAG_CULL_FRONT 2u
#define RASTER_FLAG_FRONT_COUNTER_CLOCKWISE 4u

void main() {
	RasterBig t = big.triangles[gl_VertexIndex / 3];
	uint flags = t.view.y >> 8u;
	// Facing: the sign of the homogeneous determinant, the shoelace sum's in y-down framebuffer coordinates.
	float facing = determinant(mat3(t.clip[0].xyw, t.clip[1].xyw, t.clip[2].xyw));
	bool front = (facing > 0.0) != bool(flags & RASTER_FLAG_FRONT_COUNTER_CLOCKWISE);
	bool culled = bool(flags & (front ? RASTER_FLAG_CULL_FRONT : RASTER_FLAG_CULL_BACK));
	vec4 position = t.clip[gl_VertexIndex % 3];
	gl_Position = culled ? vec4(0.0, 0.0, 0.0, 1.0) : position;
	fade_interp = t.view.y & 0xFFu;
#ifdef MODE_VISIBILITY
	name_interp = t.view.z;
#endif
	origin_interp = vec2(0.0);
	gl_ClipDistance[0] = 1.0;
	gl_ClipDistance[1] = 1.0;
	gl_ClipDistance[2] = 1.0;
	gl_ClipDistance[3] = 1.0;
	if (params.view_records != 0u && t.view.x != 0u) {
		vec4 r = shadow_views.rect[t.view.x - 1u];
		gl_ClipDistance[0] = position.x - r.x * position.w;
		gl_ClipDistance[1] = r.y * position.w - position.x;
		gl_ClipDistance[2] = position.y - r.z * position.w;
		gl_ClipDistance[3] = r.w * position.w - position.y;
		origin_interp = shadow_views.origin[t.view.x - 1u].xy;
	}
}

#else

void main() {
	vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}

#endif

#[fragment]

#version 450

#VERSION_DEFINES

#ifdef MODE_VISIBILITY
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#endif

layout(push_constant, std430) uniform Params {
	ivec2 origin;
	ivec2 size;
	uint view_records;
	uint depth_offset;
	uint batches; // MODE_VISIBILITY: the pass's.
	uint thin_casters; // MODE_VISIBILITY: 0 every pixel, 1 all but thin casters', 2 only theirs.
}
params;

#ifdef MODE_VISIBILITY
#include "compute_raster_visibility_inc.glsl"

layout(location = 0) out uvec2 visibility_id_output;
#endif

#ifdef MODE_BIG

layout(location = 0) in flat uint fade_interp;
layout(location = 1) in flat vec2 origin_interp;
#ifdef MODE_VISIBILITY
layout(location = 2) in flat uint name_interp;
#endif

void main() {
	if (fade_interp != 0u) {
		// The record's dithered crossfade (scene_forward_clustered.glsl).
		vec2 frag_coord = gl_FragCoord.xy - origin_interp;
		float share = float(fade_interp & 0x7Fu) / 127.0;
		float threshold = fract(52.9829189 * fract(dot(floor(frag_coord), vec2(0.06711056, 0.00583715))));
		if (bool(fade_interp & 0x80u) ? threshold >= share : threshold < share) {
			discard;
		}
	}
#ifdef MODE_VISIBILITY
	visibility_id_output = raster_visibility_id(name_interp, params.batches);
	if (params.thin_casters != 0u && raster_thin_caster != (params.thin_casters == 2u)) {
		discard;
	}
#endif
}

#elif defined(MODE_VISIBILITY)

layout(set = 0, binding = 0, std430) restrict readonly buffer RasterDepth {
	uint64_t data[];
}
raster_depth;

void main() {
	ivec2 p = ivec2(gl_FragCoord.xy) - params.origin;
	if (any(greaterThanEqual(p, params.size))) {
		discard;
	}
	const uint64_t pixel = raster_depth.data[params.depth_offset + uint(p.y * params.size.x + p.x)];
	const uint name = uint(pixel & 0xFFFFFFFFul);
	if (name == 0u) {
		discard;
	}
	gl_FragDepth = uintBitsToFloat(uint(pixel >> 32u));
	visibility_id_output = raster_visibility_id(name, params.batches);
	if (params.thin_casters != 0u && raster_thin_caster != (params.thin_casters == 2u)) {
		discard;
	}
}

#else

layout(set = 0, binding = 0, std430) restrict readonly buffer RasterDepth {
	uint data[];
}
raster_depth;

void main() {
	ivec2 p = ivec2(gl_FragCoord.xy) - params.origin;
	uint depth = raster_depth.data[params.depth_offset + uint(p.y * params.size.x + p.x)];
	if (depth == 0u) {
		discard;
	}
	gl_FragDepth = uintBitsToFloat(depth);
}

#endif
