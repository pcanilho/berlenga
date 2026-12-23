// Shared utilities for hit shaders (closest_hit, any_hit)
// Requires: GL_EXT_buffer_reference, GL_ARB_gpu_shader_int64, oct_inc.glsl, raytracing_inc.glsl

#include "raytracing_data_inc.glsl"

// The hit instance's record: by its primitive in a merged MultiMesh, else the first (an entry of its own). A cage tet
// entry shared by a MultiMesh's records (FLAG_CAGE_RECORD) passes the record it read from the cage record table.
uint instance_record(GeometryData geom, uint primitive_id) {
	uint divisor = geom.instance_data_primitive_divisor;
	return divisor == 0u ? 0u : primitive_id / divisor;
}

// Reads the vec4 at bit `shift` of instance_data_layout from record p_record.
vec4 fetch_instance_field(GeometryData geom, uint p_record, uint shift, vec4 fallback) {
	uint offset = (geom.instance_data_layout >> shift) & 0xffu;
	if (geom.instance_data_address == 0ul || offset == 0xffu) {
		return fallback;
	}
	uint stride = geom.instance_data_layout & 0xffu;
	FloatBuffer data = FloatBuffer(geom.instance_data_address + uint64_t(p_record * stride + offset) * 4ul);
	return vec4(data.v[0], data.v[1], data.v[2], data.v[3]);
}

vec4 fetch_instance_color(GeometryData geom, uint p_record) {
	return fetch_instance_field(geom, p_record, 8u, vec4(1.0));
}

vec4 fetch_instance_custom(GeometryData geom, uint p_record) {
	return fetch_instance_field(geom, p_record, 16u, vec4(0.0));
}

// A mesh part under MultiMesh records (FLAG_ASSEMBLY, RenderingServer.mesh_set_parts): instance_data_address is its
// RTAssemblyRecords (render_raytracing.h). Points r_part at the part records (colour, INSTANCE_CUSTOM) and r_owner at
// the owner records (ASSEMBLY_CUSTOM), and splits the copy index p_record into each one's record.
void assembly_records(GeometryData geom, uint p_record, out GeometryData r_part, out uint r_part_record, out GeometryData r_owner, out uint r_owner_record) {
	r_part = geom;
	r_owner = geom;
	r_part.instance_data_address = 0ul;
	r_owner.instance_data_address = 0ul;
	r_part_record = 0u;
	r_owner_record = 0u;
	if (geom.instance_data_address == 0ul) {
		return;
	}
	Uint32Buffer h = Uint32Buffer(geom.instance_data_address);
	uint parts = h.v[6];
	r_part.instance_data_address = uint64_t(h.v[1]) << 32ul | uint64_t(h.v[0]);
	r_part.instance_data_layout = h.v[4];
	r_owner.instance_data_address = uint64_t(h.v[3]) << 32ul | uint64_t(h.v[2]);
	r_owner.instance_data_layout = h.v[5];
	r_part_record = parts == 0u ? p_record : p_record % parts;
	r_owner_record = parts == 0u ? 0u : p_record / parts;
	// A capture of some owner records only (plant-assemblies.md step 7c): its r-th owner record is the list's word r.
	uint64_t owner_list = uint64_t(h.v[9]) << 32ul | uint64_t(h.v[8]);
	if (parts != 0u && owner_list != 0ul) {
		r_owner_record = Uint32Buffer(owner_list).v[r_owner_record];
	}
}

// A mesh part under MultiMesh records (FLAG_ASSEMBLY): the growth of each kept part record about its origin in a
// thinned level (RTAssemblyRecords::part_scale), which its merged BLAS holds and its records' transforms don't.
float assembly_part_scale(GeometryData geom) {
	if (geom.instance_data_address == 0ul) {
		return 1.0;
	}
	return uintBitsToFloat(Uint32Buffer(geom.instance_data_address).v[7]);
}

// Record p_record's leading 3x4 rows (a 3D MultiMesh record) at geom's instance data; identity without data.
mat4 fetch_record_transform(GeometryData geom, uint p_record) {
	if (geom.instance_data_address == 0ul) {
		return mat4(1.0);
	}
	uint stride = geom.instance_data_layout & 0xffu;
	FloatBuffer d = FloatBuffer(geom.instance_data_address + uint64_t(p_record * stride) * 4ul);
	return mat4(vec4(d.v[0], d.v[4], d.v[8], 0.0), vec4(d.v[1], d.v[5], d.v[9], 0.0), vec4(d.v[2], d.v[6], d.v[10], 0.0),
			vec4(d.v[3], d.v[7], d.v[11], 1.0));
}

// The hit instance's own transform in a merged MultiMesh (FLAG_INSTANCE_XFORM): the record's leading 3x4 rows.
mat4 fetch_instance_transform(GeometryData geom, uint primitive_id) {
	uint divisor = geom.instance_data_primitive_divisor;
	if (divisor == 0u) {
		return mat4(1.0);
	}
	return fetch_record_transform(geom, primitive_id / divisor);
}

// A mesh part under MultiMesh records whose copies hold owner record x part record (parts != 0: a capture or a far
// aggregate, traced in the node's space): the owner record's transform, which the TLAS row of a rested part entry
// carries instead. Identity for those entries.
mat4 assembly_owner_transform(GeometryData geom, GeometryData owner, uint owner_record) {
	if (geom.instance_data_address == 0ul || Uint32Buffer(geom.instance_data_address).v[6] == 0u) {
		return mat4(1.0);
	}
	return fetch_record_transform(owner, owner_record);
}

// ============================================================================
// VERTEX ATTRIBUTES
// ============================================================================
struct VertexAttributes {
	vec2 uv;
	vec2 uv2;
	vec3 normal;
	vec3 tangent;
	float bitangent_sign;
	vec4 color;
	bool has_uv;
	bool has_uv2;
	bool has_normal;
	bool has_tangent;
	bool has_color;
};

struct TBNResult {
	vec3 normal;
	vec3 tangent;
	vec3 binormal;
	float bitangent_sign;
};

// ============================================================================
// TRIANGLE INDEX FETCHING
// ============================================================================

// Core implementation taking an explicit primitive ID (works in any shader stage).
void get_triangle_indices_ex(in GeometryData geom, uint primitive_id, out uint i0, out uint i1, out uint i2) {
	if (geom.index_format == 2u) {
		i0 = primitive_id * 3u;
		i1 = primitive_id * 3u + 1u;
		i2 = primitive_id * 3u + 2u;
	} else if (geom.index_format == 3u) {
		// 8-bit indices (a streamed cluster's page, rt_resolve_streamed()): index_address is biased so triangle
		// primitive_id's bytes start at index_address + primitive_id * 3, which need not be word aligned.
		uint64_t at = geom.index_address + uint64_t(primitive_id) * 3ul;
		Uint32Buffer idx = Uint32Buffer(at & ~3ul);
		uint shift = uint(at & 3ul) * 8u;
		uint word0 = idx.v[0];
		// The second word only when the three bytes cross into it (the cluster's last triangle may end the page).
		uint bytes = shift <= 8u ? (word0 >> shift) : ((word0 >> shift) | (idx.v[1] << (32u - shift)));
		i0 = bytes & 0xFFu;
		i1 = (bytes >> 8) & 0xFFu;
		i2 = (bytes >> 16) & 0xFFu;
	} else if (geom.index_address != 0ul) {
		Uint32Buffer idx = Uint32Buffer(geom.index_address);
		if (geom.index_format == 0u) {
			uint byte_off = primitive_id * 6u;
			uint word0 = idx.v[byte_off >> 2];
			uint word1 = idx.v[(byte_off >> 2) + 1u];
			if ((byte_off & 3u) == 0u) {
				i0 = word0 & 0xFFFFu;
				i1 = word0 >> 16;
				i2 = word1 & 0xFFFFu;
			} else {
				i0 = word0 >> 16;
				i1 = word1 & 0xFFFFu;
				i2 = word1 >> 16;
			}
		} else {
			i0 = idx.v[primitive_id * 3u];
			i1 = idx.v[primitive_id * 3u + 1u];
			i2 = idx.v[primitive_id * 3u + 2u];
		}
	} else {
		i0 = i1 = i2 = 0u;
	}
}

// Streamed clusters (docs/ideas/geometry-streaming-pool.md "Step 5b"): a cached LOD level whose CLAS were built from
// resident geometry pages reads the hit triangle's indices, positions and attributes from the cluster's page, so its
// mesh buffers need not stay resident. Rewrites geom to address the page: 8-bit indices local to the cluster, the
// page's streams at the cluster's first vertex. Leaves geom as it is when the table has no page for the triangle or
// the page's streams don't match the mesh's layout (the mesh's own buffers then answer, as without streaming).
#define RT_POSITIONS_QUANTIZED 0x80000000u

// A quantized page cluster's vertex (GeometryPageBuilder, docs/ideas/geometry-page-quantization.md): its block holds
// int32 min[3], the bit widths (x | y << 5 | z << 10), then the offsets packed LSB first; float(min + offset) * 2^-P,
// exact, the read the raster's mesh stage and the CLAS builds use.
uint rt_quantized_bits(Uint32Buffer p_block, uint p_at, uint p_bits) {
	uint word = 4u + (p_at >> 5u);
	uint shift = p_at & 31u;
	uint value = p_block.v[word] >> shift;
	if (shift != 0u) {
		value |= p_block.v[word + 1u] << (32u - shift);
	}
	return p_bits == 0u ? 0u : value & ((1u << p_bits) - 1u);
}

vec3 rt_quantized_position(uint64_t p_vertex_address, uint p_stride, uint p_index) {
	Uint32Buffer b = Uint32Buffer(p_vertex_address + uint64_t(p_stride & 0xFFFFFFu));
	float step = ldexp(1.0, 64 - int((p_stride >> 24u) & 0x7Fu));
	uint widths = b.v[3];
	uint bx = widths & 31u;
	uint by = (widths >> 5u) & 31u;
	uint bz = (widths >> 10u) & 31u;
	uint at = p_index * (bx + by + bz);
	ivec3 lo = ivec3(int(b.v[0]), int(b.v[1]), int(b.v[2]));
	ivec3 offset = ivec3(int(rt_quantized_bits(b, at, bx)), int(rt_quantized_bits(b, at + bx, by)), int(rt_quantized_bits(b, at + bx + by, bz)));
	return vec3(lo + offset) * step;
}

#ifdef RT_STREAMED_CLUSTERS
// Row 0: x = cluster count. Rows 1..count, ascending first triangle: x = first triangle, y = the PageCluster's byte
// offset in the page, zw = page address (0: not built from a page).
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RTStreamedClusterRows {
	uvec4 rows[];
};

void rt_resolve_streamed(inout GeometryData geom, uint p_primitive) {
	if (geom.streamed_clusters_address == 0ul) {
		return;
	}
	RTStreamedClusterRows table = RTStreamedClusterRows(geom.streamed_clusters_address);
	uint count = table.rows[0].x;
	if (count == 0u) {
		return;
	}
	uint lo = 0u;
	uint hi = count;
	while (lo + 1u < hi) {
		uint mid = (lo + hi) >> 1u;
		if (table.rows[1u + mid].x <= p_primitive) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	uvec4 row = table.rows[1u + lo];
	uint64_t page = packUint2x32(row.zw);
	if (page == 0ul || row.x > p_primitive) {
		return;
	}
	Uint32Buffer pw = Uint32Buffer(page);
	// PageCluster (GeometryPageBuilder): source cluster, index offset, first vertex u16 | vertex count - 1 u8 |
	// triangle count - 1 u8.
	uint cw = row.y >> 2u;
	uint index_offset = pw.v[cw + 1u];
	uint packed = pw.v[cw + 2u];
	uint first_vertex = packed & 0xFFFFu;
	if (p_primitive - row.x > (packed >> 24u)) {
		return;
	}
	// PageHeader words: 5 stream count, 8-11 stream offsets, 12-15 stream strides. Stream 0 is float3 positions,
	// then the normal/tangent stream and the attribute stream when the mesh has them.
	uint stream_count = pw.v[5];
	uint next = 1u;
	uint nt = geom.normal_byte_offset != OFFSET_NONE ? next++ : 0u;
	uint attr = (geom.attribute_address != 0ul && geom.attribute_stride > 0u) ? next++ : 0u;
	// Stream 0: float3 positions, or quantized (stride 0, PageHeader word 18 = 1; docs/ideas/geometry-page-quantization.md).
	bool quantized = pw.v[12] == 0u && pw.v[18] == 1u;
	if (next > stream_count || (pw.v[12] != 12u && !quantized) || (nt != 0u && pw.v[12u + nt] != geom.normal_stride) || (attr != 0u && pw.v[12u + attr] != geom.attribute_stride)) {
		return;
	}
	uint64_t vertices = page + uint64_t(pw.v[8] + (quantized ? 0u : first_vertex * 12u));
	if (nt != 0u) {
		uint64_t nt_at = page + uint64_t(pw.v[8u + nt] + first_vertex * geom.normal_stride);
		uint mesh_nt = geom.vertex_count * geom.position_stride; // The mesh's normal/tangent stream follows its positions.
		geom.normal_byte_offset = uint(nt_at - vertices) + (geom.normal_byte_offset - mesh_nt);
		if (geom.tangent_byte_offset != OFFSET_NONE) {
			geom.tangent_byte_offset = uint(nt_at - vertices) + (geom.tangent_byte_offset - mesh_nt);
		}
	}
	if ((geom.flags & FLAG_COMPRESSED) != 0u) {
		// A compressed mesh: positions come from the float3 stream (stride 12 below), the tangent angles (the
		// compressed positions' w) from the page's copy of the mesh's own position stream, the last one
		// (MeshStorage::mesh_surface_get_page_raster_table()); it follows stream 0, so the offset is positive.
		uint own = stream_count - 1u;
		if (own < next || pw.v[12u + own] != 8u) {
			return;
		}
		geom.tangent_byte_offset = uint(page + uint64_t(pw.v[8u + own] + first_vertex * 8u) - vertices);
	}
	if (attr != 0u) {
		geom.attribute_address = page + uint64_t(pw.v[8u + attr] + first_vertex * geom.attribute_stride);
	}
	geom.vertex_address = vertices;
	geom.position_stride = 12u;
	if (quantized) {
		// RT_POSITIONS_QUANTIZED: the cluster's block, from the stream's table (cluster index from the PageCluster's
		// offset), and P, packed where the stride goes: 1 | P + 64 (7 bits) | block offset from vertex_address.
		uint cluster_in_page = (row.y - pw.v[7]) >> 5u;
		uint block = pw.v[(pw.v[8] >> 2u) + cluster_in_page];
		geom.position_stride = RT_POSITIONS_QUANTIZED | (uint(int(pw.v[19]) + 64) << 24u) | (block - pw.v[8]);
	}
	geom.vertex_count = ((packed >> 16u) & 0xFFu) + 1u;
	geom.index_address = page + uint64_t(index_offset) - uint64_t(row.x) * 3ul;
	geom.index_format = 3u;
}
#else
#define rt_resolve_streamed(m_geom, m_primitive)
#endif

// Other stages that include this define RT_HIT_PRIMITIVE_ID themselves (the raygen's inline shadow rays: never called).
#if defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT) || defined(RT_STAGE_INTERSECTION) || defined(RT_STAGE_CALLABLE) || defined(RT_HIT_PRIMITIVE_ID)
#ifndef RT_HIT_PRIMITIVE_ID
#define RT_HIT_PRIMITIVE_ID RT_GL_PRIMITIVE_ID
#endif
// Convenience wrapper using the hit's primitive (hit shaders only).
void get_triangle_indices(in GeometryData geom, out uint i0, out uint i1, out uint i2) {
	get_triangle_indices_ex(geom, RT_HIT_PRIMITIVE_ID, i0, i1, i2);
}
#endif

// ============================================================================
// FACING
// ============================================================================
#if defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT)
// Raster FRONT_FACING of a triangle hit: the winding of the triangle vertex() output, as seen from the ray origin.
bool rt_triangle_front_facing(in GeometryData geom) {
	return (gl_HitKindEXT == gl_HitKindFrontFacingTriangleEXT) != ((geom.flags & FLAG_FACING_INVERTED) != 0u);
}
#elif defined(RT_STAGE_CALLABLE)
bool rt_triangle_front_facing(in GeometryData geom) {
	return rt_call_front_facing != ((geom.flags & FLAG_FACING_INVERTED) != 0u);
}
#endif

// The shading normal p_normal, flipped on back faces of materials raster flips it for (DO_SIDE_CHECK).
vec3 rt_side_checked_normal(in GeometryData geom, vec3 p_normal, bool p_front_facing) {
	return (!p_front_facing && (geom.flags & FLAG_SIDE_CHECK) != 0u) ? -p_normal : p_normal;
}

// ============================================================================
// UV FETCHING
// ============================================================================

// The attribute buffer row of vertex p_index: a merged MultiMesh (FLAG_SHARED_ATTRIBUTES) reads the source mesh's
// attributes, so copy r's vertex r * V + v reads row v.
uint rt_attribute_vertex(in GeometryData geom, uint p_index) {
	if ((geom.flags & FLAG_SHARED_ATTRIBUTES) == 0u) {
		return p_index;
	}
	uint copies = max(geom.primitive_count / max(geom.instance_data_primitive_divisor, 1u), 1u);
	return p_index % max(geom.vertex_count / copies, 1u);
}

vec2 fetch_uv_vertex(in GeometryData geom, uint byte_offset, uint scale_packed, uint p_index) {
	uint index = rt_attribute_vertex(geom, p_index);
	uint stride_words = geom.attribute_stride >> 2;
	uint uv_word_offset = byte_offset >> 2;

	if ((geom.flags & FLAG_COMPRESSED_UV) != 0u) {
		Uint32Buffer attributes = Uint32Buffer(geom.attribute_address);
		uint packed_uv = attributes.v[index * stride_words + uv_word_offset];
		vec2 uv = vec2(float(packed_uv & 0xFFFFu), float(packed_uv >> 16)) / 65535.0;
		vec2 scale = unpackHalf2x16(scale_packed);
		return (scale.x != 0.0 || scale.y != 0.0) ? (uv - 0.5) * scale : uv;
	}

	FloatBuffer attributes = FloatBuffer(geom.attribute_address);
	uint offset = index * stride_words + uv_word_offset;
	return vec2(attributes.v[offset], attributes.v[offset + 1u]);
}

vec2 fetch_uv_at(in GeometryData geom, uint byte_offset, uint scale_packed, uint i0, uint i1, uint i2, vec3 bary) {
	if (byte_offset == OFFSET_NONE || geom.attribute_address == 0ul) {
		return vec2(0.0);
	}

	vec2 uv0 = fetch_uv_vertex(geom, byte_offset, scale_packed, i0);
	vec2 uv1 = fetch_uv_vertex(geom, byte_offset, scale_packed, i1);
	vec2 uv2 = fetch_uv_vertex(geom, byte_offset, scale_packed, i2);

	return bary.x * uv0 + bary.y * uv1 + bary.z * uv2;
}

vec2 fetch_uv(in GeometryData geom, uint i0, uint i1, uint i2, vec3 bary) {
	return fetch_uv_at(geom, geom.uv_byte_offset, geom.uv_scale_packed, i0, i1, i2, bary);
}

vec2 fetch_uv2(in GeometryData geom, uint i0, uint i1, uint i2, vec3 bary) {
	return fetch_uv_at(geom, geom.uv2_byte_offset, geom.uv2_scale_packed, i0, i1, i2, bary);
}

// ============================================================================
// CUSTOM0-3 VERTEX ATTRIBUTES (GeometryData::custom_layout)
// ============================================================================
// Byte size of a custom attribute format (RSE::ArrayCustomFormat).
uint custom_attrib_size(uint fmt) {
	return fmt == 3u || fmt == 5u ? 8u : (fmt == 6u ? 12u : (fmt == 7u ? 16u : 4u));
}

vec4 fetch_custom_vertex(in GeometryData geom, uint word_offset, uint fmt, uint index) {
	Uint32Buffer attr = Uint32Buffer(geom.attribute_address);
	uint w = rt_attribute_vertex(geom, index) * (geom.attribute_stride >> 2u) + word_offset;
	switch (fmt) {
		case 0u:
			return unpackUnorm4x8(attr.v[w]);
		case 1u:
			return unpackSnorm4x8(attr.v[w]);
		case 2u:
			return vec4(unpackHalf2x16(attr.v[w]), 0.0, 0.0);
		case 3u:
			return vec4(unpackHalf2x16(attr.v[w]), unpackHalf2x16(attr.v[w + 1u]));
		case 4u:
			return vec4(uintBitsToFloat(attr.v[w]), 0.0, 0.0, 0.0);
		case 5u:
			return vec4(uintBitsToFloat(attr.v[w]), uintBitsToFloat(attr.v[w + 1u]), 0.0, 0.0);
		case 6u:
			return vec4(uintBitsToFloat(attr.v[w]), uintBitsToFloat(attr.v[w + 1u]), uintBitsToFloat(attr.v[w + 2u]), 0.0);
		default:
			return vec4(uintBitsToFloat(attr.v[w]), uintBitsToFloat(attr.v[w + 1u]), uintBitsToFloat(attr.v[w + 2u]), uintBitsToFloat(attr.v[w + 3u]));
	}
}

// CUSTOM<p_index> at the hit, interpolated as raster's varyings are; zero when the mesh has none.
vec4 fetch_custom_attrib(in GeometryData geom, uint p_index, uint i0, uint i1, uint i2, vec3 bary) {
	uint layout_bits = geom.custom_layout;
	if (geom.attribute_address == 0ul || ((layout_bits >> (8u + 4u * p_index)) & 8u) == 0u) {
		return vec4(0.0);
	}
	uint offset = layout_bits & 0xFFu;
	for (uint k = 0u; k < p_index; k++) {
		uint f = (layout_bits >> (8u + 4u * k)) & 0xFu;
		if ((f & 8u) != 0u) {
			offset += custom_attrib_size(f & 7u);
		}
	}
	uint fmt = (layout_bits >> (8u + 4u * p_index)) & 7u;
	uint word_offset = offset >> 2u;
	return bary.x * fetch_custom_vertex(geom, word_offset, fmt, i0) + bary.y * fetch_custom_vertex(geom, word_offset, fmt, i1) +
			bary.z * fetch_custom_vertex(geom, word_offset, fmt, i2);
}

// ============================================================================
// VERTEX COLOR FETCHING (RGBA8 packed in uint32)
// ============================================================================
vec4 fetch_color(in GeometryData geom, uint i0, uint i1, uint i2, vec3 bary) {
	if (geom.color_byte_offset == OFFSET_NONE || geom.attribute_address == 0ul) {
		return vec4(1.0);
	}

	Uint32Buffer attr = Uint32Buffer(geom.attribute_address);
	uint stride_words = geom.attribute_stride >> 2;
	uint color_word_off = geom.color_byte_offset >> 2;

	vec4 col0 = unpackUnorm4x8(attr.v[rt_attribute_vertex(geom, i0) * stride_words + color_word_off]);
	vec4 col1 = unpackUnorm4x8(attr.v[rt_attribute_vertex(geom, i1) * stride_words + color_word_off]);
	vec4 col2 = unpackUnorm4x8(attr.v[rt_attribute_vertex(geom, i2) * stride_words + color_word_off]);

	return bary.x * col0 + bary.y * col1 + bary.z * col2;
}

// ============================================================================
// TBN FETCHING
// ============================================================================
void axis_angle_to_tbn(vec3 axis, float angle, out vec3 tangent, out vec3 binormal, out vec3 normal) {
	float c = cos(angle);
	float s = sin(angle);
	vec3 omc_axis = (1.0 - c) * axis;
	vec3 s_axis = s * axis;
	tangent = omc_axis.xxx * axis + vec3(c, -s_axis.z, s_axis.y);
	binormal = omc_axis.yyy * axis + vec3(s_axis.z, c, -s_axis.x);
	normal = omc_axis.zzz * axis + vec3(-s_axis.y, s_axis.x, c);
}

TBNResult fetch_tbn_compressed_vertex(in GeometryData geom, uint idx) {
	TBNResult result;
	Uint32Buffer vb = Uint32Buffer(geom.vertex_address);

	uint norm_base = geom.normal_byte_offset >> 2;
	uint norm_stride = geom.normal_stride >> 2;
	uint n_packed = vb.v[norm_base + idx * norm_stride];
	vec2 axis_oct = vec2(float(n_packed & 0xFFFFu), float(n_packed >> 16)) / 65535.0 * 2.0 - 1.0;
	vec3 axis = oct_to_vec3(axis_oct);

	// The tangent angle is the compressed position's w: in the vertex stream, or for a streamed page's hit
	// (rt_resolve_streamed) in the page's own compressed position stream, tangent_byte_offset from vertex_address
	// (compressed meshes have no tangent stream of their own, so the field is free there).
	uint angle_word = geom.tangent_byte_offset != OFFSET_NONE ? (geom.tangent_byte_offset >> 2u) + idx * 2u + 1u : idx * 2u + 1u;
	uint pos_word1 = vb.v[angle_word];
	float angle_raw = float(pos_word1 >> 16) / 65535.0;

	result.bitangent_sign = angle_raw > 0.5 ? 1.0 : -1.0;
	float angle = abs(angle_raw * 2.0 - 1.0) * PI;

	axis_angle_to_tbn(axis, angle, result.tangent, result.binormal, result.normal);
	result.binormal *= result.bitangent_sign;

	return result;
}

TBNResult fetch_tbn_uncompressed_vertex(in GeometryData geom, uint idx) {
	TBNResult result;
	Uint32Buffer vb = Uint32Buffer(geom.vertex_address);

	uint norm_base = geom.normal_byte_offset >> 2;
	uint norm_stride = geom.normal_stride >> 2;

	uint n_packed = vb.v[norm_base + idx * norm_stride];
	vec2 n_oct = vec2(float(n_packed & 0xFFFFu), float(n_packed >> 16)) / 65535.0 * 2.0 - 1.0;
	result.normal = oct_to_vec3(n_oct);

	if (geom.normal_stride >= 8u) {
		uint t_packed = vb.v[norm_base + idx * norm_stride + 1u];
		vec2 t_raw = vec2(float(t_packed & 0xFFFFu), float(t_packed >> 16)) / 65535.0 * 2.0 - 1.0;

		vec2 t_oct = vec2(t_raw.x, abs(t_raw.y) * 2.0 - 1.0);
		result.tangent = oct_to_vec3(t_oct);
		result.bitangent_sign = sign(t_raw.y);
		result.binormal = normalize(cross(result.normal, result.tangent) * result.bitangent_sign);
	} else {
		result.tangent = vec3(1.0, 0.0, 0.0);
		result.binormal = vec3(0.0, 0.0, 1.0);
		result.bitangent_sign = 1.0;
	}

	return result;
}

TBNResult fetch_tbn(in GeometryData geom, uint i0, uint i1, uint i2, vec3 bary) {
	TBNResult result;
	result.normal = vec3(0.0, 1.0, 0.0);
	result.tangent = vec3(1.0, 0.0, 0.0);
	result.binormal = vec3(0.0, 0.0, 1.0);
	result.bitangent_sign = 1.0;

	if (geom.normal_byte_offset == OFFSET_NONE || geom.vertex_address == 0ul) {
		return result;
	}

	bool compressed = (geom.flags & FLAG_COMPRESSED) != 0u;

	TBNResult t0, t1, t2;
	if (compressed) {
		t0 = fetch_tbn_compressed_vertex(geom, i0);
		t1 = fetch_tbn_compressed_vertex(geom, i1);
		t2 = fetch_tbn_compressed_vertex(geom, i2);
	} else {
		t0 = fetch_tbn_uncompressed_vertex(geom, i0);
		t1 = fetch_tbn_uncompressed_vertex(geom, i1);
		t2 = fetch_tbn_uncompressed_vertex(geom, i2);
	}

	result.normal = normalize(bary.x * t0.normal + bary.y * t1.normal + bary.z * t2.normal);
	result.tangent = normalize(bary.x * t0.tangent + bary.y * t1.tangent + bary.z * t2.tangent);
	result.binormal = normalize(bary.x * t0.binormal + bary.y * t1.binormal + bary.z * t2.binormal);
	result.bitangent_sign = sign(bary.x * t0.bitangent_sign + bary.y * t1.bitangent_sign + bary.z * t2.bitangent_sign);

	return result;
}

// ============================================================================
// VERTEX ATTRIBUTE FETCHING (requires hitAttributeEXT vec2 attribs to be declared)
// ============================================================================
#define FETCH_UV (1u << 0)
#define FETCH_TBN (1u << 1)
#define FETCH_COLOR (1u << 2)
#define FETCH_UV2 (1u << 3)
#define FETCH_ALL (FETCH_UV | FETCH_UV2 | FETCH_TBN | FETCH_COLOR)

#ifdef RT_HIT_ATTRIBS_DECLARED
VertexAttributes fetch_vertex_attributes(in GeometryData geom, vec2 hit_attribs, uint fetch_flags) {
	VertexAttributes attrs;
	attrs.uv = vec2(0.0);
	attrs.uv2 = vec2(0.0);
	attrs.normal = vec3(0.0, 1.0, 0.0);
	attrs.tangent = vec3(1.0, 0.0, 0.0);
	attrs.bitangent_sign = 1.0;
	attrs.color = vec4(1.0);
	attrs.has_uv = false;
	attrs.has_uv2 = false;
	attrs.has_normal = false;
	attrs.has_tangent = false;
	attrs.has_color = false;

	uint i0, i1, i2;
	get_triangle_indices(geom, i0, i1, i2);

	vec3 bary = vec3(1.0 - hit_attribs.x - hit_attribs.y, hit_attribs.x, hit_attribs.y);

	if ((fetch_flags & FETCH_UV) != 0u && geom.uv_byte_offset != OFFSET_NONE) {
		attrs.uv = fetch_uv(geom, i0, i1, i2, bary);
		attrs.has_uv = true;
	}

	if ((fetch_flags & FETCH_UV2) != 0u && geom.uv2_byte_offset != OFFSET_NONE) {
		attrs.uv2 = fetch_uv2(geom, i0, i1, i2, bary);
		attrs.has_uv2 = true;
	}

	if ((fetch_flags & FETCH_COLOR) != 0u && geom.color_byte_offset != OFFSET_NONE) {
		attrs.color = fetch_color(geom, i0, i1, i2, bary);
		attrs.has_color = true;
	}

	if ((fetch_flags & FETCH_TBN) != 0u && geom.normal_byte_offset != OFFSET_NONE) {
		TBNResult tbn = fetch_tbn(geom, i0, i1, i2, bary);
		attrs.normal = tbn.normal;
		attrs.tangent = tbn.tangent;
		attrs.bitangent_sign = tbn.bitangent_sign;
		attrs.has_normal = true;
		attrs.has_tangent = true;
	}

	return attrs;
}

// The rest pose of a captured triangle at the hit: vertex()'s inputs (VERTEX, NORMAL, TANGENT, BINORMAL), stored by the
// capture in BLAS space and interpolated with the hit's barycentrics. False when the capture didn't keep them.
// Raster runs vertex() on these, so re-running it on them gives the hit the varyings raster interpolates.
bool fetch_rest_attributes(in GeometryData geom, vec2 hit_attribs, out vec3 r_vertex, out TBNResult r_tbn) {
	r_vertex = vec3(0.0);
	r_tbn.normal = vec3(0.0, 1.0, 0.0);
	r_tbn.tangent = vec3(1.0, 0.0, 0.0);
	r_tbn.binormal = vec3(0.0, 0.0, 1.0);
	r_tbn.bitangent_sign = 1.0;
	if ((geom.flags & FLAG_REST) == 0u || geom.vertex_address == 0ul) {
		return false;
	}
	uint i0, i1, i2;
	get_triangle_indices(geom, i0, i1, i2);
	vec3 bary = vec3(1.0 - hit_attribs.x - hit_attribs.y, hit_attribs.x, hit_attribs.y);

	// The rest block mirrors the captured one: float3 positions, then the packed TBN at the same relative offsets.
	GeometryData rest = geom;
	rest.vertex_address = geom.vertex_address + uint64_t(geom.rest_byte_offset);
	rest.flags &= ~FLAG_COMPRESSED;
	Uint32Buffer vb = Uint32Buffer(rest.vertex_address);
	vec3 p0 = uintBitsToFloat(uvec3(vb.v[i0 * 3u], vb.v[i0 * 3u + 1u], vb.v[i0 * 3u + 2u]));
	vec3 p1 = uintBitsToFloat(uvec3(vb.v[i1 * 3u], vb.v[i1 * 3u + 1u], vb.v[i1 * 3u + 2u]));
	vec3 p2 = uintBitsToFloat(uvec3(vb.v[i2 * 3u], vb.v[i2 * 3u + 1u], vb.v[i2 * 3u + 2u]));
	r_vertex = bary.x * p0 + bary.y * p1 + bary.z * p2;
	r_tbn = fetch_tbn(rest, i0, i1, i2, bary);
	return true;
}
#endif
