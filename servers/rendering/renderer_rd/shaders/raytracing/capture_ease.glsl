#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Eases a captured plant onto the shape it has once it follows its cage (render_raytracing.cpp, ease_captures();
// docs/ideas/capture-memory-budget.md): each captured point goes `weight` of the way from where vertex() put it to where
// the cage does. A cage bends a stem in straight pieces and its leaves have no swing of their own, so without this a
// plant would jump on the frame it changes over. One dispatch a plant and surface. A plant's own surface goes to its
// finest cage level: the tet that holds the point at rest, moved by the tet's captured corners. A mesh part
// (RenderingServer.mesh_set_parts()) goes to the plant's pose (plant_poses.glsl), as it does while it rests.

layout(set = 0, binding = 0, std430) restrict buffer Arena {
	uint words[]; // Captures in the layout of rt_capture_inc.glsl.
}
arena;

layout(set = 0, binding = 1, std430) restrict readonly buffer Tets {
	uvec4 corners[]; // Per tet of every cage, its corners (indices into its cage's corners).
}
tets;

layout(set = 0, binding = 2, std430) restrict readonly buffer RestInverse {
	vec4 rows[]; // Per tet, three rows: from mesh space to the tet's unit frame.
}
rest;

layout(push_constant, std430) uniform Params {
	vec4 pose_inverse[3]; // Rows: from mesh space to the frame of the pose points.
	uint position_word; // The plant's first captured point, and its packed normal and tangent.
	uint tbn_word;
	uint rest_position_word; // The same points as vertex() got them.
	uint rest_tbn_word;
	uint count;
	uint tbn_stride; // Words: 0 without normals, 2 with tangents.
	uint corner_word; // The plant's captured cage corners.
	uint rest_corner_word; // The same corners at rest.
	uint pose_first; // The four pose points among them.
	uint tet_first; // Its cage's finest tets.
	uint tet_count; // 0: a mesh part, which follows the pose.
	float weight;
}
params;

vec3 point(uint p_word, uint p_index) {
	uint w = p_word + p_index * 3u;
	return uintBitsToFloat(uvec3(arena.words[w], arena.words[w + 1u], arena.words[w + 2u]));
}

// The frame spanned by four points.
mat4 frame(vec3 p_0, vec3 p_1, vec3 p_2, vec3 p_3) {
	return mat4(vec4(p_1 - p_0, 0.0), vec4(p_2 - p_0, 0.0), vec4(p_3 - p_0, 0.0), vec4(p_0, 1.0));
}

mat4 pose_frame(uint p_word) {
	uint f = params.pose_first;
	return frame(point(p_word, f), point(p_word, f + 1u), point(p_word, f + 2u), point(p_word, f + 3u));
}

mat4 rows_to_mat4(vec4 p_r0, vec4 p_r1, vec4 p_r2) {
	return transpose(mat4(p_r0, p_r1, p_r2, vec4(0.0, 0.0, 0.0, 1.0)));
}

bool has_basis(mat3 p_basis) {
	float volume = abs(determinant(p_basis));
	return volume > 1e-18 && volume < 1e18;
}

// The packing of rt_capture_inc.glsl.
vec2 sign_not_zero(vec2 p_v) {
	return mix(vec2(-1.0), vec2(1.0), greaterThanEqual(p_v, vec2(0.0)));
}

vec2 vec3_to_oct(vec3 p_n) {
	vec2 o = p_n.xy / (abs(p_n.x) + abs(p_n.y) + abs(p_n.z));
	o = p_n.z >= 0.0 ? o : (1.0 - abs(o.yx)) * sign_not_zero(o);
	return o * 0.5 + 0.5;
}

vec3 oct_to_vec3(vec2 p_oct) {
	vec2 o = p_oct * 2.0 - 1.0;
	vec3 v = vec3(o, 1.0 - abs(o.x) - abs(o.y));
	if (v.z < 0.0) {
		v.xy = (1.0 - abs(v.yx)) * sign_not_zero(v.xy);
	}
	return normalize(v);
}

vec2 unpack_unorm2(uint p_word) {
	return vec2(p_word & 0xFFFFu, p_word >> 16u) / 65535.0;
}

uint pack_unorm2(vec2 p_value) {
	uvec2 v = uvec2(clamp(ivec2(p_value * 65535.0 + 0.5), ivec2(0), ivec2(0xFFFF)));
	return v.x | (v.y << 16);
}

vec3 mix_direction(vec3 p_from, vec3 p_to) {
	float len = length(p_to);
	vec3 v = mix(p_from, len > 1e-12 ? p_to / len : p_from, params.weight);
	return dot(v, v) > 1e-6 ? normalize(v) : p_from; // Opposite ways: no turn between them.
}

void main() {
	uint i = (gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x) * 64u + gl_LocalInvocationID.x;
	if (i >= params.count) {
		return;
	}
	mat4 rest_pose = pose_frame(params.rest_corner_word);
	if (!has_basis(mat3(rest_pose))) {
		return;
	}
	vec3 from = point(params.position_word, i);
	vec3 at_rest = point(params.rest_position_word, i);
	mat4 moves; // What the cage does to the point, in capture space.
	if (params.tet_count == 0u) {
		moves = pose_frame(params.corner_word) * inverse(rest_pose);
	} else {
		// The plant's record transform, from its points at rest.
		mat4 to_mesh = inverse(rest_pose * rows_to_mat4(params.pose_inverse[0], params.pose_inverse[1], params.pose_inverse[2]));
		vec4 v = vec4((to_mesh * vec4(at_rest, 1.0)).xyz, 1.0);
		uint tet = params.tet_first;
		float inside = -1e30;
		for (uint t = params.tet_first; t < params.tet_first + params.tet_count; t++) {
			vec3 l = vec3(dot(rest.rows[t * 3u], v), dot(rest.rows[t * 3u + 1u], v), dot(rest.rows[t * 3u + 2u], v));
			float least = min(min(l.x, l.y), min(l.z, 1.0 - l.x - l.y - l.z));
			if (least > inside) {
				inside = least;
				tet = t;
			}
			if (least >= 0.0) {
				break;
			}
		}
		uvec4 c = tets.corners[tet];
		uint w = params.corner_word;
		moves = frame(point(w, c.x), point(w, c.y), point(w, c.z), point(w, c.w)) * rows_to_mat4(rest.rows[tet * 3u], rest.rows[tet * 3u + 1u], rest.rows[tet * 3u + 2u]) * to_mesh;
	}
	vec3 to = (moves * vec4(at_rest, 1.0)).xyz;
	if (any(isnan(to)) || any(isinf(to))) {
		return;
	}
	uvec3 bits = floatBitsToUint(mix(from, to, params.weight));
	uint w = params.position_word + i * 3u;
	arena.words[w] = bits.x;
	arena.words[w + 1u] = bits.y;
	arena.words[w + 2u] = bits.z;

	if (params.tbn_stride == 0u || !has_basis(mat3(moves))) {
		return;
	}
	w = params.tbn_word + i * params.tbn_stride;
	uint rest_w = params.rest_tbn_word + i * params.tbn_stride;
	vec3 n = mix_direction(oct_to_vec3(unpack_unorm2(arena.words[w])), transpose(inverse(mat3(moves))) * oct_to_vec3(unpack_unorm2(arena.words[rest_w])));
	arena.words[w] = pack_unorm2(vec3_to_oct(n));
	if (params.tbn_stride == 2u) {
		// The binormal's sign is folded into y: it stays the captured one.
		vec2 t_oct = unpack_unorm2(arena.words[w + 1u]);
		vec2 rest_oct = unpack_unorm2(arena.words[rest_w + 1u]);
		bool positive = t_oct.y >= 0.5;
		t_oct.y = abs(t_oct.y * 2.0 - 1.0);
		rest_oct.y = abs(rest_oct.y * 2.0 - 1.0);
		vec2 o = vec3_to_oct(mix_direction(oct_to_vec3(t_oct), mat3(moves) * oct_to_vec3(rest_oct)));
		o.y = o.y * 0.5 + 0.5;
		o.y = positive ? o.y : 1.0 - o.y;
		arena.words[w + 1u] = pack_unorm2(o);
	}
}
