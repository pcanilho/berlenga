#[compute]

#version 450

#VERSION_DEFINES

// RendererRD::VisibleDraws: which of a few world boxes does a pixel of this view see into, in front of the opaque
// scene? MODE_TEST marks them, one segment per pixel centre (where a surface in the box would be shaded); MODE_ARGS
// then writes each box's indirect draw arguments: its draw when it is seen and not yet drawn since its last request.

#ifdef MODE_TEST
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#else
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#endif

struct Slot {
	uint visible;
	uint drawn_serial;
	uint clear_args[4]; // vertices, instances, first vertex, first instance
	uint draw_args[5]; // indices, instances, first index, vertex offset, first instance
	uint pad[5];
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
	uint index_count;
	uint instance_count;
	uint pad0;
	uint pad1;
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

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.size))) {
		return;
	}
	float depth = texelFetch(depth_buffer, pos + params.origin, 0).r;
	vec2 ndc = (vec2(pos) + 0.5) / vec2(params.size) * 2.0 - 1.0;
	// Reverse Z: 1 is the near plane.
	vec4 near_h = params.inv_projection * vec4(ndc, 1.0, 1.0);
	vec4 end_h = params.inv_projection * vec4(ndc, depth, 1.0);
	vec3 from = near_h.xyz / near_h.w;
	vec3 along = end_h.xyz / end_h.w - from;
	// Slabs (Kay and Kajiya 1986), over the segment.
	vec3 inv_along = 1.0 / mix(along, vec3(1e-20), lessThan(abs(along), vec3(1e-20)));
	for (uint i = 0; i < params.item_count; i++) {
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
	if (draw) {
		slots.data[item.slot].drawn_serial = item.serial;
	}
	slots.data[item.slot].clear_args = uint[](3, draw ? 1 : 0, 0, 0);
	slots.data[item.slot].draw_args = uint[](item.index_count, draw ? item.instance_count : 0, 0, 0, 0);
}

#endif
