// Vertex fetch from a surface's buffers by device address (the header of its meshlet buffer, mesh_storage_meshlets.cpp),
// for the stages without fixed-function vertex input: the mesh stage (scene_forward_clustered_mesh_fetch_inc.glsl) and
// the compute rasterizer (scene_compute_raster.glsl). Included after the vertex stage's declarations, whose inputs are
// plain globals there.

struct MeshFetch {
	uvec2 vertex_address;
	uvec2 attribute_address;
	uvec2 normal_address;
	uint position_stride;
	uint normal_stride;
	uint attribute_stride;
	uint attribute_offsets[8]; // color, uv, uv2, custom0-3
	uint arrays;
	uint custom_formats;
};

MeshFetch mesh_read_fetch(MeshWords p_m) {
	MeshFetch f;
	f.vertex_address = uvec2(p_m.w[0], p_m.w[1]);
	f.attribute_address = uvec2(p_m.w[2], p_m.w[3]);
	f.position_stride = p_m.w[4];
	f.normal_address = mesh_address_add(f.vertex_address, p_m.w[5]);
	f.normal_stride = p_m.w[6];
	f.attribute_stride = p_m.w[7];
	for (uint i = 0; i < 4; i++) {
		uint o = p_m.w[8 + i];
		f.attribute_offsets[i * 2 + 0] = o & 0xFFFF;
		f.attribute_offsets[i * 2 + 1] = o >> 16;
	}
	f.arrays = p_m.w[12];
	f.custom_formats = p_m.w[13];
	return f;
}

vec4 mesh_read_custom(uvec2 p_address, uint p_format) {
	MeshWords a = MeshWords(p_address);
	switch (p_format) {
		case 0:
			return unpackUnorm4x8(a.w[0]);
		case 1:
			return unpackSnorm4x8(a.w[0]);
		case 2:
			return vec4(unpackHalf2x16(a.w[0]), 0.0, 1.0);
		case 3:
			return vec4(unpackHalf2x16(a.w[0]), unpackHalf2x16(a.w[1]));
		case 4:
			return vec4(uintBitsToFloat(a.w[0]), 0.0, 0.0, 1.0);
		case 5:
			return vec4(uintBitsToFloat(a.w[0]), uintBitsToFloat(a.w[1]), 0.0, 1.0);
		case 6:
			return vec4(uintBitsToFloat(a.w[0]), uintBitsToFloat(a.w[1]), uintBitsToFloat(a.w[2]), 1.0);
		default:
			return vec4(uintBitsToFloat(a.w[0]), uintBitsToFloat(a.w[1]), uintBitsToFloat(a.w[2]), uintBitsToFloat(a.w[3]));
	}
}

vec2 mesh_read_uv(uvec2 p_address, bool p_compressed) {
	MeshWords a = MeshWords(p_address);
	return p_compressed ? unpackUnorm2x16(a.w[0]) : vec2(uintBitsToFloat(a.w[0]), uintBitsToFloat(a.w[1]));
}

// Fills the stage input globals for vertex p_vertex with what the fixed-function fetch gives the vertex path,
// defaults included (mesh_storage.cpp, _mesh_surface_generate_vertex_format).
void mesh_fetch_vertex(MeshFetch f, uint p_vertex) {
	const bool compressed = bool(f.arrays & (1u << 16));
	MeshWords p = MeshWords(mesh_address_add(f.vertex_address, p_vertex * f.position_stride));
	if (compressed) {
		vertex_angle_attrib = vec4(unpackUnorm2x16(p.w[0]), unpackUnorm2x16(p.w[1]));
	} else {
		vertex_angle_attrib = vec4(uintBitsToFloat(p.w[0]), uintBitsToFloat(p.w[1]), uintBitsToFloat(p.w[2]), 1.0);
	}
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	if (bool(f.arrays & (1u << 1))) {
		MeshWords n = MeshWords(mesh_address_add(f.normal_address, p_vertex * f.normal_stride));
		// Uncompressed reads 4 components even without tangents (the next normal, padded at the end), as the vertex
		// format does.
		axis_tangent_attrib = compressed ? vec4(unpackUnorm2x16(n.w[0]), 0.0, 1.0) : vec4(unpackUnorm2x16(n.w[0]), unpackUnorm2x16(n.w[1]));
	} else {
		axis_tangent_attrib = vec4(1.0, 0.0, 0.0, 1.0);
	}
#endif
	uvec2 attributes = mesh_address_add(f.attribute_address, p_vertex * f.attribute_stride);
#if defined(COLOR_USED)
	color_attrib = bool(f.arrays & (1u << 3)) ? unpackUnorm4x8(MeshWords(mesh_address_add(attributes, f.attribute_offsets[0])).w[0]) : vec4(1.0);
#endif
#ifdef UV_USED
	uv_attrib = bool(f.arrays & (1u << 4)) ? mesh_read_uv(mesh_address_add(attributes, f.attribute_offsets[1]), compressed) : vec2(0.0);
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(MODE_RENDER_MATERIAL)
	uv2_attrib = bool(f.arrays & (1u << 5)) ? mesh_read_uv(mesh_address_add(attributes, f.attribute_offsets[2]), compressed) : vec2(0.0);
#endif
#if defined(CUSTOM0_USED)
	custom0_attrib = bool(f.arrays & (1u << 6)) ? mesh_read_custom(mesh_address_add(attributes, f.attribute_offsets[3]), (f.custom_formats >> 0) & 7) : vec4(0.0);
#endif
#if defined(CUSTOM1_USED)
	custom1_attrib = bool(f.arrays & (1u << 7)) ? mesh_read_custom(mesh_address_add(attributes, f.attribute_offsets[4]), (f.custom_formats >> 3) & 7) : vec4(0.0);
#endif
#if defined(CUSTOM2_USED)
	custom2_attrib = bool(f.arrays & (1u << 8)) ? mesh_read_custom(mesh_address_add(attributes, f.attribute_offsets[5]), (f.custom_formats >> 6) & 7) : vec4(0.0);
#endif
#if defined(CUSTOM3_USED)
	custom3_attrib = bool(f.arrays & (1u << 9)) ? mesh_read_custom(mesh_address_add(attributes, f.attribute_offsets[6]), (f.custom_formats >> 9) & 7) : vec4(0.0);
#endif
#ifdef MOTION_VECTORS
	// Static surfaces only: the previous vertex is this one (the transforms carry the motion).
	previous_vertex_attrib = vertex_angle_attrib;
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	previous_normal_attrib = axis_tangent_attrib;
#endif
#endif
#if defined(BONES_USED) || defined(USE_PARTICLE_TRAILS)
	bone_attrib = uvec4(0);
#endif
#if defined(WEIGHTS_USED) || defined(USE_PARTICLE_TRAILS)
	weight_attrib = vec4(0.0);
#endif
}
