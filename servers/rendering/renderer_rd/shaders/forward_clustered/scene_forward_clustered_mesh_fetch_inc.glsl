// Mesh stage of the Forward+ mesh shading variant: vertex fetch and main (see scene_forward_clustered_mesh_inc.glsl).
// Included after the stage input declarations, which the mesh stage turns into the globals filled here.

// Invariant as the vertex path's gl_Position: the depth prepass and the colour pass (depth test EQUAL) must agree
// whichever path drew each. Declared after the vertex code's declarations: single-pass shadow cascades clip by
// gl_ClipDistance, which ShaderRD turns into MESH_CLIP_DISTANCES there (_mesh_stage_from_vertex()).
out gl_MeshPerVertexEXT {
	invariant vec4 gl_Position;
#ifdef MESH_CLIP_DISTANCES
	float gl_ClipDistance[MESH_CLIP_DISTANCES];
#endif
}
gl_MeshVerticesEXT[];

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

void vertex_main();

#ifdef MESH_PAGES

// A byte of a page (triangles are three bytes each, unaligned).
uint mesh_page_byte(uvec2 p_page, uint p_offset) {
	return (MeshWords(p_page).w[p_offset >> 2] >> ((p_offset & 3u) * 8u)) & 0xFFu;
}

// Quantized page positions (GeometryPageBuilder, docs/ideas/geometry-page-quantization.md): the cluster's block holds
// int32 min[3], the bit widths (x | y << 5 | z << 10), then each vertex's x, y, z offsets packed LSB first. The same
// read as GeometryPageBuilder::read_quantized_positions(), the hit resolve and the CLAS records: float(min + offset)
// times 2^-P, exact (grid values stay under 2^24).
uint mesh_page_bits(MeshWords p_block, uint p_at, uint p_bits) {
	const uint word = 4u + (p_at >> 5u);
	const uint shift = p_at & 31u;
	uint value = p_block.w[word] >> shift;
	if (shift != 0u) {
		value |= p_block.w[word + 1u] << (32u - shift);
	}
	return p_bits == 0u ? 0u : value & ((1u << p_bits) - 1u);
}

vec3 mesh_page_quantized_position(MeshWords p_block, uint p_vertex, float p_step) {
	const uint widths = p_block.w[3];
	const uint bx = widths & 31u;
	const uint by = (widths >> 5u) & 31u;
	const uint bz = (widths >> 10u) & 31u;
	const uint at = p_vertex * (bx + by + bz);
	const ivec3 lo = ivec3(int(p_block.w[0]), int(p_block.w[1]), int(p_block.w[2]));
	const ivec3 offset = ivec3(int(mesh_page_bits(p_block, at, bx)), int(mesh_page_bits(p_block, at + bx, by)), int(mesh_page_bits(p_block, at + bx + by, bz)));
	return vec3(lo + offset) * p_step;
}

void main() {
	// The job's record (GeometryPageRaster): entry = (page address, cluster in the page).
	const uint pair = mesh_payload.first + ((mesh_payload.lanes[gl_WorkGroupID.x >> 2] >> ((gl_WorkGroupID.x & 3u) * 8u)) & 0xFFu);
	uint entry = pair;
	if (bool(draw_call.mesh_flags & MESH_FLAG_RECHECK)) {
		entry = mesh_recheck_list.data[draw_call.mesh_recheck_offset + pair].y;
	}
	MeshWords record = MeshWords(draw_call.meshlet_address);
	const uint e = MESH_PAGE_RECORD_WORDS + entry * 4u;
	// A MultiMesh copy's list slot (the vertex code reads its record through the cull list, as culled draws do).
	mesh_instance_offset = sc_multimesh() ? record.w[e + 3] : 0u;
	const uvec2 page = uvec2(record.w[e + 0], record.w[e + 1]);
	MeshWords p = MeshWords(page);
	const uint c = (p.w[7] >> 2) + record.w[e + 2] * 8u; // PageHeader.clusters_offset; PageCluster is 8 words.
	const uint index_offset = p.w[c + 1];
	const uint packed = p.w[c + 2];
	const uint first_vertex = packed & 0xFFFFu;
	// A page cluster holds at most MESH_MAX_VERTICES vertices and MESH_MAX_TRIANGLES triangles (the builder's limits);
	// the counts are clamped so no read of a page can make the stage write past its outputs.
	const uint vertex_count = min(((packed >> 16) & 0xFFu) + 1u, uint(MESH_MAX_VERTICES));
	const uint triangle_count = min((packed >> 24) + 1u, uint(MESH_MAX_TRIANGLES));
	SetMeshOutputsEXT(vertex_count, triangle_count);

	// The surface's fetch layout, with its streams where this page holds them (PageHeader.stream_offsets, word 8).
	MeshWords header = MeshWords(uvec2(record.w[4], record.w[5]));
	MeshFetch f = mesh_read_fetch(header);
	const uint streams = header.w[14];
	f.vertex_address = mesh_address_add(page, p.w[8 + ((streams >> 16) & 0xFFu)]);
	f.normal_address = (streams & 0xFFu) != 0xFFu ? mesh_address_add(page, p.w[8 + (streams & 0xFFu)]) : page;
	f.attribute_address = ((streams >> 8) & 0xFFu) != 0xFFu ? mesh_address_add(page, p.w[8 + ((streams >> 8) & 0xFFu)]) : page;
	// A quantized position stream (stride 0): this cluster's block, through the stream's table of block offsets.
	const uint position_stream = (streams >> 16) & 0xFFu;
	const bool quantized = p.w[12 + position_stream] == 0u;
	MeshWords block = p;
	float step = 1.0;
	if (quantized) {
		block = MeshWords(mesh_address_add(page, p.w[(p.w[8 + position_stream] >> 2) + record.w[e + 2]]));
		step = ldexp(1.0, -int(p.w[19])); // PageHeader.position_precision; ldexp is exact, exp2 need not be.
	}
	for (uint v = gl_LocalInvocationIndex; v < vertex_count; v += MESH_TASK_GROUP) {
		// The page keeps no mesh vertex index: VERTEX_ID is the page's.
		mesh_vertex_index = first_vertex + v;
		mesh_fetch_vertex(f, first_vertex + v);
		if (quantized) {
			vertex_angle_attrib = vec4(mesh_page_quantized_position(block, v, step), 1.0);
#ifdef MOTION_VECTORS
			previous_vertex_attrib = vertex_angle_attrib;
#endif
		}
		vertex_main();
		gl_MeshVerticesEXT[v].gl_Position = mesh_gl_position;
		mesh_store_varyings(v);
	}
	for (uint t = gl_LocalInvocationIndex; t < triangle_count; t += MESH_TASK_GROUP) {
		const uint o = index_offset + t * 3u;
		gl_PrimitiveTriangleIndicesEXT[t] = min(uvec3(mesh_page_byte(page, o), mesh_page_byte(page, o + 1u), mesh_page_byte(page, o + 2u)), uvec3(vertex_count - 1u));
	}
}

#else

void main() {
	const uint pair = mesh_payload.first + ((mesh_payload.lanes[gl_WorkGroupID.x >> 2] >> ((gl_WorkGroupID.x & 3u) * 8u)) & 0xFFu);
	uint meshlet;
	if (bool(draw_call.mesh_flags & MESH_FLAG_RECHECK)) {
		const uvec2 e = mesh_recheck_list.data[draw_call.mesh_recheck_offset + pair];
		mesh_instance_offset = e.x;
		meshlet = draw_call.meshlet_first + e.y;
	} else {
		mesh_instance_offset = pair / max(draw_call.meshlet_count, 1u);
		meshlet = draw_call.meshlet_first + pair - mesh_instance_offset * draw_call.meshlet_count;
	}
	MeshWords m = MeshWords(draw_call.meshlet_address);
	const uint r = MESH_HEADER_WORDS + meshlet * MESH_RECORD_WORDS;
	const uint first_vertex = m.w[r + 5];
	const uint first_triangle = m.w[r + 6];
	const uint counts = m.w[r + 7];
	const uint vertex_count = counts & 0xFF;
	const uint triangle_count = counts >> 8;
	SetMeshOutputsEXT(vertex_count, triangle_count);

	MeshFetch f = mesh_read_fetch(m);
	for (uint v = gl_LocalInvocationIndex; v < vertex_count; v += MESH_TASK_GROUP) {
		mesh_vertex_index = m.w[first_vertex + v];
		mesh_fetch_vertex(f, mesh_vertex_index);
		vertex_main();
		gl_MeshVerticesEXT[v].gl_Position = mesh_gl_position;
		mesh_store_varyings(v);
	}
	for (uint t = gl_LocalInvocationIndex; t < triangle_count; t += MESH_TASK_GROUP) {
		const uint p = m.w[first_triangle + t];
		gl_PrimitiveTriangleIndicesEXT[t] = uvec3(p & 0xFF, (p >> 8) & 0xFF, (p >> 16) & 0xFF);
	}
}

#endif // MESH_PAGES
