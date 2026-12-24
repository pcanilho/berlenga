// A surface's meshlet buffer, read by device address (layout: mesh_storage_meshlets.cpp).

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

#define MESH_HEADER_WORDS 16
#define MESH_RECORD_WORDS 8

// clang-format off
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer MeshWords {
	uint w[];
};
// clang-format on

uvec2 mesh_address_add(uvec2 p_address, uint p_bytes) {
	uint lo = p_address.x + p_bytes;
	return uvec2(lo, p_address.y + (lo < p_address.x ? 1u : 0u));
}
