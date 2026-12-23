#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Grass patches (docs/ideas/grass-patches.md): the geometry of a rested grass tile's own BLAS, every live blade
// of it (rest_records_compact.glsl's list) in the node's space, so the tile is one TLAS instance instead of one a blade.
// MODE_VERTICES: one thread a vertex of every live blade, its variant's captured position through record x
// RT_REST_TRANSFORM, as multimesh_tlas_records.glsl places a blade's own instance.
// MODE_INDICES: one thread an index, blade b's indices the variants' plus b * vertex_count. One buffer for every tile of
// the same blade mesh, written once.

layout(buffer_reference, std430, buffer_reference_align = 4) restrict readonly buffer Words {
	uint v[];
};

#ifdef MODE_VERTICES
layout(set = 0, binding = 0, std430) restrict writeonly buffer Positions {
	float positions[]; // float3 a vertex.
};

layout(set = 0, binding = 1, std430) restrict readonly buffer MultiMeshRecords {
	float mm[]; // Row-major 3x4 transform first, mm_stride floats a record.
};

// The tile's rest records: 16 words a copy (RT_REST_TRANSFORM's rows, then RT_REST_VARIANT), then the live list.
layout(set = 0, binding = 2, std430) restrict readonly buffer RestRecords {
	uint rest[];
};

layout(set = 0, binding = 3, std430) restrict readonly buffer Variants {
	uvec2 variants[]; // Per variant, the address of its float3 positions.
};
#endif

#ifdef MODE_INDICES
layout(set = 0, binding = 0, std430) restrict writeonly buffer Indices {
	uint indices[];
};
#endif

layout(push_constant, std430) uniform Params {
	uint blades;
	uint vertex_count; // Of a blade.
	uint index_count; // Of a blade.
	uint index_format; // The variants': 0 16 bit, 1 32 bit, 2 none (three vertices a triangle).
	uvec2 index_address;
	uint mm_first; // Float offset of the MultiMesh's first record.
	uint mm_stride;
	uint live_first; // Of the live list, in the rest records.
	uint variant_first; // Of the tile's set, in Variants.
	uint pad[2];
	vec4 origin; // The patch's, in the node's space: the positions are relative to it.
}
params;

mat4 rows_to_matrix(vec4 p_x, vec4 p_y, vec4 p_z) {
	return transpose(mat4(p_x, p_y, p_z, vec4(0.0, 0.0, 0.0, 1.0)));
}

void main() {
	uint thread = gl_WorkGroupID.y * gl_NumWorkGroups.x * 64u + gl_GlobalInvocationID.x;
#ifdef MODE_VERTICES
	uint blade = thread / params.vertex_count;
	uint index = thread % params.vertex_count;
	if (blade >= params.blades) {
		return;
	}
	uint copy = rest[params.live_first + blade];
	uint d = params.mm_first + copy * params.mm_stride;
	mat4 record = rows_to_matrix(vec4(mm[d], mm[d + 1u], mm[d + 2u], mm[d + 3u]), vec4(mm[d + 4u], mm[d + 5u], mm[d + 6u], mm[d + 7u]), vec4(mm[d + 8u], mm[d + 9u], mm[d + 10u], mm[d + 11u]));
	uint b = copy * 16u;
	mat4 shape = rows_to_matrix(uintBitsToFloat(uvec4(rest[b], rest[b + 1u], rest[b + 2u], rest[b + 3u])),
			uintBitsToFloat(uvec4(rest[b + 4u], rest[b + 5u], rest[b + 6u], rest[b + 7u])),
			uintBitsToFloat(uvec4(rest[b + 8u], rest[b + 9u], rest[b + 10u], rest[b + 11u])));
	Words source = Words(variants[params.variant_first + rest[b + 12u]]);
	uint s = index * 3u;
	record[3].xyz -= params.origin.xyz;
	vec3 position = (record * (shape * vec4(uintBitsToFloat(source.v[s]), uintBitsToFloat(source.v[s + 1u]), uintBitsToFloat(source.v[s + 2u]), 1.0))).xyz;
	uint o = thread * 3u;
	positions[o] = position.x;
	positions[o + 1u] = position.y;
	positions[o + 2u] = position.z;
#endif
#ifdef MODE_INDICES
	uint blade = thread / params.index_count;
	uint index = thread % params.index_count;
	if (blade >= params.blades) {
		return;
	}
	uint value = index;
	if (params.index_format == 1u) {
		value = Words(params.index_address).v[index];
	} else if (params.index_format == 0u) {
		value = (Words(params.index_address).v[index >> 1u] >> ((index & 1u) * 16u)) & 0xFFFFu;
	}
	indices[thread] = value + blade * params.vertex_count;
#endif
}
