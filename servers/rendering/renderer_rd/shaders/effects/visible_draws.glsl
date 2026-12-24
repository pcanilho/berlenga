#[compute]

#version 450

#VERSION_DEFINES

// RendererRD::VisibleDraws: which of a few world boxes does a pixel of this view see into, in front of the opaque
// scene? MODE_TEST marks them, one segment per pixel centre (where a surface in the box would be shaded); MODE_ARGS
// then writes each box's indirect arguments: its work when it is seen and not yet done since its last request, else none.

#ifdef MODE_TEST
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#else
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#endif

struct Slot {
	uint visible;
	uint drawn_serial;
	uint seen_serial; // the last request a view saw the box of
	uint args[9]; // of two indirect calls: four, then five
	uint pad[4];
};

layout(set = 0, binding = 0, std430) restrict buffer Slots {
	Slot data[];
}
slots;

struct Item {
	vec3 box_min; // about the camera
	uint slot;
	vec3 box_max;
	uint serial;
	uint args[9];
	uint pad[3];
};

layout(set = 0, binding = 1, std430) restrict readonly buffer Items {
	Item data[];
}
items;

#ifdef MODE_TEST
layout(set = 0, binding = 2) uniform sampler2D depth_buffer;
#endif

layout(push_constant, std430) uniform Params {
	mat4 inv_projection; // clip to world, about the camera
	ivec2 origin;
	ivec2 size;
	uint item_count;
	uint flags;
	uint pad0;
	uint pad1;
}
params;

#define FLAG_ASSUME_VISIBLE 1

#ifdef MODE_TEST

#define ITEM_WORDS 8 // MAX_SLOTS / 32

shared uint group_far; // the depth of the group's farthest pixel (its bits: they order as positive floats do)
shared uint group_items[ITEM_WORDS]; // the items its pixels have to test

// The point of the pixel plane's position p_ndc at a depth, about the camera. Reverse Z: 1 is the near plane.
vec3 point_at(vec2 p_ndc, float p_depth) {
	vec4 h = params.inv_projection * vec4(p_ndc, p_depth, 1.0);
	return h.xyz / h.w;
}

// Whether the box may meet the group's frustum down to its farthest pixel: false only when a face of the box or a side of
// the frustum parts them (the tiled light culling's test, Harada, McKee and Yang 2012, "Forward+").
bool group_meets(vec3 p_near[4], vec3 p_far[4], vec3 p_min, vec3 p_max) {
	vec3 lo = min(min(min(p_near[0], p_near[1]), min(p_near[2], p_near[3])), min(min(p_far[0], p_far[1]), min(p_far[2], p_far[3])));
	vec3 hi = max(max(max(p_near[0], p_near[1]), max(p_near[2], p_near[3])), max(max(p_far[0], p_far[1]), max(p_far[2], p_far[3])));
	vec3 pad = vec3(1e-2) + 1e-5 * max(abs(lo), abs(hi));
	if (any(greaterThan(p_min, hi + pad)) || any(lessThan(p_max, lo - pad))) {
		return false;
	}
	vec3 middle = 0.25 * (p_far[0] + p_far[1] + p_far[2] + p_far[3]);
	vec3 centre = 0.5 * (p_min + p_max);
	vec3 half_size = 0.5 * (p_max - p_min) + pad;
	for (int s = 0; s < 4; s++) {
		vec3 n = cross(p_far[(s + 1) & 3] - p_far[s], p_near[s] - p_far[s]);
		n *= dot(n, middle - p_far[s]) < 0.0 ? -1.0 : 1.0; // into the frustum
		if (dot(n, centre - p_far[s]) + dot(abs(n), half_size) < 0.0) {
			return false;
		}
	}
	return true;
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	bool inside = all(lessThan(pos, params.size));
	if (gl_LocalInvocationIndex == 0u) {
		group_far = 0xFFFFFFFFu;
		for (int w = 0; w < ITEM_WORDS; w++) {
			group_items[w] = 0u;
		}
	}
	memoryBarrierShared();
	barrier();

	float depth = 0.0;
	if (inside) {
		depth = texelFetch(depth_buffer, pos + params.origin, 0).r;
		atomicMin(group_far, floatBitsToUint(max(depth, 0.0)));
	}
	memoryBarrierShared();
	barrier();

	// Most groups see into none of the boxes: the group leaves those out first, an item an invocation.
	{
		float far_depth = uintBitsToFloat(group_far);
		vec2 corner = vec2(gl_WorkGroupID.xy * 8u);
		vec3 near_points[4];
		vec3 far_points[4];
		const vec2 corners[4] = vec2[](vec2(0.0, 0.0), vec2(8.0, 0.0), vec2(8.0, 8.0), vec2(0.0, 8.0));
		for (int c = 0; c < 4; c++) {
			vec2 at = (corner + corners[c]) / vec2(params.size) * 2.0 - 1.0;
			near_points[c] = point_at(at, 1.0);
			far_points[c] = point_at(at, far_depth);
		}
		for (uint i = gl_LocalInvocationIndex; i < params.item_count; i += 64u) {
			if (slots.data[items.data[i].slot].visible == 0u && group_meets(near_points, far_points, items.data[i].box_min, items.data[i].box_max)) {
				atomicOr(group_items[i >> 5u], 1u << (i & 31u));
			}
		}
	}
	memoryBarrierShared();
	barrier();
	if (!inside) {
		return;
	}

	vec2 ndc = (vec2(pos) + 0.5) / vec2(params.size) * 2.0 - 1.0;
	vec3 from = point_at(ndc, 1.0);
	vec3 along = point_at(ndc, depth) - from;
	// Slabs (Kay and Kajiya 1986), over the segment.
	vec3 inv_along = 1.0 / mix(along, vec3(1e-20), lessThan(abs(along), vec3(1e-20)));
	for (uint w = 0u; w * 32u < params.item_count; w++) {
		uint left = group_items[w];
		while (left != 0u) {
			uint i = w * 32u + uint(findLSB(left));
			left &= left - 1u;
			vec3 t0 = (items.data[i].box_min - from) * inv_along;
			vec3 t1 = (items.data[i].box_max - from) * inv_along;
			vec3 t_in = min(t0, t1);
			vec3 t_out = max(t0, t1);
			float enter = max(max(t_in.x, t_in.y), max(t_in.z, 0.0));
			float leave = min(min(t_out.x, t_out.y), min(t_out.z, 1.0));
			if (enter <= leave) {
				uint slot = items.data[i].slot;
				if (slots.data[slot].visible == 0) { // most pixels find it set
					slots.data[slot].visible = 1;
				}
			}
		}
	}
}

#else

void main() {
	uint i = gl_GlobalInvocationID.x;
	if (i >= params.item_count) {
		return;
	}
	Item item = items.data[i];
	bool seen = slots.data[item.slot].visible != 0 || (params.flags & FLAG_ASSUME_VISIBLE) != 0;
	bool draw = seen && slots.data[item.slot].drawn_serial != item.serial;
	slots.data[item.slot].visible = 0;
	if (seen) {
		slots.data[item.slot].seen_serial = item.serial;
	}
	if (draw) {
		slots.data[item.slot].drawn_serial = item.serial;
	}
	for (uint a = 0; a < 9; a++) {
		slots.data[item.slot].args[a] = draw ? item.args[a] : 0;
	}
}

#endif
