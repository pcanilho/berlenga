/**************************************************************************/
/*  mesh_storage_meshlets.cpp                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

// Meshlets for the mesh shading raster path (docs/ideas/raster-mesh-shader-clusters.md, step 2). Every static
// triangle surface is split into meshlets by meshoptimizer on a worker thread right after it is added; the result is
// one storage buffer per surface that the task and mesh shaders read:
//
//   header (16 words):   vertex buffer address, attribute buffer address (2 words each), position stride, byte offset
//                        of the normal stream, normal stride, attribute stride, attribute byte offsets (color | uv << 16,
//                        uv2 | custom0 << 16, custom1 | custom2 << 16, custom3), arrays present and custom formats, vertex count
//                        (the mesh stage fetches vertices from it, docs in scene_forward_clustered_mesh_inc.glsl), then from a
//                        triangle word to the word that holds its place in the level's index buffer (0: none kept)
//   record i (8 words):  center.xyz, radius (floats), cone axis xyz + cutoff (4 x snorm8), first vertex word,
//                        first triangle word, vertex_count | triangle_count << 8
//   vertex words:        mesh vertex index per meshlet vertex
//   triangle words:      one word per triangle, local corners i0 | i1 << 8 | i2 << 16
//   place words:         where the camera's compute rasterizer needs them for the visibility IDs, one per triangle
//
// A cluster level (cluster_meshlets()) has the same layout with its clusters' triangles, each with its place in its
// cluster in bits 24-31 of its word, then a word per cluster: count | first meshlet << 8.
//
// Word offsets are absolute in the buffer. meshlet_lods[0] covers the full index buffer, meshlet_lods[1..] the LODs.
// 64 vertices and 124 triangles a meshlet: meshoptimizer's recommendation for NVIDIA (multiple of 4 triangles under
// the 126 the hardware packs best, Kubisch "Introduction to Turing Mesh Shaders"), also fine on AMD and Intel.
// Cone weight 0.25: meshoptimizer's suggested value when the cones are used for backface culling.

#include "mesh_storage.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "servers/rendering/renderer_rd/storage_rd/cluster_pack.h"
#include "servers/rendering/rendering_server.h"

namespace RendererRD {

static constexpr uint32_t MESHLET_MAX_VERTICES = 64;
static constexpr uint32_t MESHLET_MAX_TRIANGLES = 124;
static constexpr float MESHLET_CONE_WEIGHT = 0.25f;
static constexpr uint32_t MESHLET_RECORD_WORDS = 8;
static constexpr uint32_t MESHLET_HEADER_WORDS = 16;
// The compute rasterizer draws meshes a MultiMesh repeats: a level of more triangles is drawn by its clusters or whole.
// A tree's finest is 80,000 to 260,000, up to about 2 MB of meshlets.
static constexpr uint32_t MESHLET_COMPUTE_RASTER_MAX_TRIANGLES = 1 << 18;
static constexpr uint64_t MESHLET_READ_BYTES = 8 * 1024 * 1024; // Read back a frame for the meshlets it asks for.

struct MeshletJob {
	uint64_t format = 0;
	uint32_t vertex_count = 0;
	AABB aabb;
	Vector<uint8_t> vertex_data;
	Vector<uint8_t> index_data; // Empty for non-indexed surfaces.
	Vector<Vector<uint8_t>> lod_index_data;
	LocalVector<bool> heavy_levels; // Left without meshlets (MESHLET_COMPUTE_RASTER_MAX_TRIANGLES); empty: none.
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID; // INVALID_TASK_ID while queued.
	uint32_t queued_frames = 0; // meshlets_process() calls spent in the queue.
	bool places = false; // Keep each triangle's place in its level's index buffer.
	bool wants_read = false; // Asked for after the surface was made: its geometry comes back from the GPU first.
	uint64_t read_id = 0; // In meshlet_reads; 0: not reading.
	uint32_t reads_left = 0;
	void *surface = nullptr; // Its Mesh::Surface, while reading.

	// Result: words of the buffer, then first meshlet and meshlet count per level.
	LocalVector<uint32_t> words;
	LocalVector<uint32_t> lod_offsets;
	LocalVector<uint32_t> lod_counts;
	LocalVector<float> lod_edges; // Mean longest edge per level.
};

// The meshlets of a surface's cluster levels, asked for once a MultiMesh draws them in compute: rocks, terrain and
// buildings have clusters too, and no use for these.
struct ClusterMeshletJob {
	struct Level {
		Vector<uint8_t> indices;
		Vector<uint8_t> rows; // ClusterPack::encode_rows()
		uint32_t count = 0;
		LocalVector<uint32_t> words;
		uint32_t table = 0;
	};
	uint64_t id = 0;
	void *surface = nullptr; // Its Mesh::Surface; none once that dropped its clusters.
	uint64_t format = 0;
	uint32_t vertex_count = 0;
	bool index_16 = false;
	LocalVector<Level> levels;
	bool read = false; // Its reads are asked for.
	uint32_t reads_left = 0;
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
};

void MeshStorage::mesh_fetch_header(uint64_t p_format, uint32_t p_vertex_count, uint32_t *r_words) {
	uint32_t *w = r_words;
	memset(w, 0, MESHLET_HEADER_WORDS * 4);
	uint32_t attrib_offsets[RSE::ARRAY_MAX] = {};
	uint32_t attrib_stride_bytes = 0;
	for (int a = RSE::ARRAY_COLOR; a <= RSE::ARRAY_CUSTOM3; a++) {
		if (a == RSE::ARRAY_BONES || a == RSE::ARRAY_WEIGHTS || !(p_format & (1ULL << a))) {
			continue;
		}
		attrib_offsets[a] = attrib_stride_bytes;
		uint32_t size = 4;
		if (a == RSE::ARRAY_TEX_UV || a == RSE::ARRAY_TEX_UV2) {
			size = (p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) ? 4 : 8;
		} else if (a >= RSE::ARRAY_CUSTOM0) {
			static const uint32_t custom_size[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
			size = custom_size[(p_format >> (RSE::ARRAY_FORMAT_CUSTOM_BASE + (a - RSE::ARRAY_CUSTOM0) * RSE::ARRAY_FORMAT_CUSTOM_BITS)) & RSE::ARRAY_FORMAT_CUSTOM_MASK];
		}
		attrib_stride_bytes += size;
	}
	const bool compressed = p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	const uint32_t position_stride_bytes = compressed ? 8 : 12;
	uint32_t normal_bytes = 0;
	if (p_format & RSE::ARRAY_FORMAT_NORMAL) {
		normal_bytes = (compressed || !(p_format & RSE::ARRAY_FORMAT_TANGENT)) ? 4 : 8;
	}
	w[4] = position_stride_bytes;
	w[5] = position_stride_bytes * p_vertex_count;
	w[6] = normal_bytes;
	w[7] = attrib_stride_bytes;
	w[8] = attrib_offsets[RSE::ARRAY_COLOR] | (attrib_offsets[RSE::ARRAY_TEX_UV] << 16);
	w[9] = attrib_offsets[RSE::ARRAY_TEX_UV2] | (attrib_offsets[RSE::ARRAY_CUSTOM0] << 16);
	w[10] = attrib_offsets[RSE::ARRAY_CUSTOM1] | (attrib_offsets[RSE::ARRAY_CUSTOM2] << 16);
	w[11] = attrib_offsets[RSE::ARRAY_CUSTOM3];
	// Which arrays exist (bits as in the surface format, vertex to custom3), compressed in bit 16; then the four
	// custom formats, 3 bits each.
	w[12] = uint32_t(p_format & ((1u << (RSE::ARRAY_CUSTOM3 + 1)) - 1)) | (compressed ? (1u << 16) : 0u);
	w[13] = uint32_t((p_format >> RSE::ARRAY_FORMAT_CUSTOM_BASE) & ((1u << (RSE::ARRAY_FORMAT_CUSTOM_BITS * 4)) - 1));
	w[14] = p_vertex_count;
}

// A triangle by its vertices, whichever corner comes first.
struct MeshletTriangle {
	uint32_t v[3] = {};

	MeshletTriangle() {}
	MeshletTriangle(uint32_t p_a, uint32_t p_b, uint32_t p_c) {
		const uint32_t given[3] = { p_a, p_b, p_c };
		const uint32_t least = p_a <= p_b && p_a <= p_c ? 0 : (p_b <= p_c ? 1 : 2);
		for (uint32_t c = 0; c < 3; c++) {
			v[c] = given[(least + c) % 3];
		}
	}
	bool operator==(const MeshletTriangle &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1] && v[2] == p_other.v[2]; }
	static uint32_t hash(const MeshletTriangle &p_triangle) { return hash_fmix32(hash_murmur3_one_32(p_triangle.v[2], hash_murmur3_one_32(p_triangle.v[1], hash_murmur3_one_32(p_triangle.v[0])))); }
};

// On a worker: the compute rasterizer's meshlets of a cluster level, whose clusters hold up to 128
// vertices. A cluster's triangles come in an order that keeps neighbours together, so each run of them that names no
// more than a meshlet's vertices is one. Returns the word its table of clusters starts at, 0 when it has none.
uint32_t MeshStorage::cluster_meshlets(uint64_t p_format, uint32_t p_vertex_count, const Vector<uint8_t> &p_indices, bool p_index_16, const Vector<uint8_t> &p_rows, uint32_t p_count, LocalVector<uint32_t> &r_words) {
	const uint32_t index_count = p_indices.size() / (p_index_16 ? 2 : 4);
	ERR_FAIL_COND_V(uint64_t(p_rows.size()) < (ClusterPack::HEADER_WORDS + uint64_t(p_count) * ClusterPack::ROW_WORDS) * sizeof(uint32_t), 0);
	const uint8_t *ir = p_indices.ptr();
	LocalVector<uint32_t> counts; // Per meshlet: vertices | triangles << 8.
	LocalVector<uint32_t> vertices;
	LocalVector<uint32_t> triangles;
	LocalVector<uint32_t> clusters;
	clusters.resize(p_count);
	for (uint32_t c = 0; c < p_count; c++) {
		uint32_t range[2]; // First index, and triangles - 1 in the low 16 bits (ClusterPack::encode_rows()).
		memcpy(range, p_rows.ptr() + (ClusterPack::HEADER_WORDS + c * ClusterPack::ROW_WORDS + 5) * sizeof(uint32_t), sizeof(range));
		range[1] = ((range[1] & 0xFFFF) + 1) * 3;
		ERR_FAIL_COND_V(range[1] / 3 > 256 || uint64_t(range[0]) + range[1] > index_count, 0);
		const uint32_t first_meshlet = counts.size();
		uint32_t first_vertex = vertices.size();
		uint32_t in_meshlet = 0;
		for (uint32_t t = 0; t < range[1] / 3; t++) {
			uint32_t at[3];
			for (uint32_t attempt = 0; attempt < 2; attempt++) {
				const uint32_t held = vertices.size();
				for (uint32_t k = 0; k < 3; k++) {
					const uint32_t i = range[0] + t * 3 + k;
					uint32_t vertex;
					if (p_index_16) {
						uint16_t x;
						memcpy(&x, ir + i * 2, 2);
						vertex = x;
					} else {
						memcpy(&vertex, ir + i * 4, 4);
					}
					uint32_t v = first_vertex;
					while (v < vertices.size() && vertices[v] != vertex) {
						v++;
					}
					if (v == vertices.size()) {
						vertices.push_back(vertex);
					}
					at[k] = v - first_vertex;
				}
				if (vertices.size() - first_vertex <= MESHLET_MAX_VERTICES && in_meshlet < MESHLET_MAX_TRIANGLES) {
					break;
				}
				// It starts the next one.
				vertices.resize(held);
				counts.push_back((held - first_vertex) | (in_meshlet << 8));
				first_vertex = held;
				in_meshlet = 0;
			}
			triangles.push_back(at[0] | (at[1] << 8) | (at[2] << 16) | (t << 24));
			in_meshlet++;
		}
		if (in_meshlet > 0) {
			counts.push_back((vertices.size() - first_vertex) | (in_meshlet << 8));
		}
		const uint32_t count = counts.size() - first_meshlet;
		ERR_FAIL_COND_V(count > 255 || first_meshlet >= (1u << 24), 0);
		clusters[c] = count | (first_meshlet << 8);
	}
	const uint32_t vertex_base = MESHLET_HEADER_WORDS + counts.size() * MESHLET_RECORD_WORDS;
	const uint32_t triangle_base = vertex_base + vertices.size();
	const uint32_t cluster_base = triangle_base + triangles.size();
	r_words.resize(cluster_base + clusters.size());
	uint32_t *w = r_words.ptr();
	memset(w, 0, vertex_base * sizeof(uint32_t));
	mesh_fetch_header(p_format, p_vertex_count, w); // But for the buffers' addresses.
	uint32_t vertex = vertex_base;
	uint32_t triangle = triangle_base;
	for (uint32_t m = 0; m < counts.size(); m++) {
		uint32_t *r = w + MESHLET_HEADER_WORDS + m * MESHLET_RECORD_WORDS;
		r[5] = vertex;
		r[6] = triangle;
		r[7] = counts[m];
		vertex += counts[m] & 0xFF;
		triangle += counts[m] >> 8;
	}
	memcpy(w + vertex_base, vertices.ptr(), vertices.size() * sizeof(uint32_t));
	memcpy(w + triangle_base, triangles.ptr(), triangles.size() * sizeof(uint32_t));
	memcpy(w + cluster_base, clusters.ptr(), clusters.size() * sizeof(uint32_t));
	return cluster_base;
}

void MeshStorage::_meshlets_build_job(void *p_job) {
	MeshletJob *job = static_cast<MeshletJob *>(p_job);
	const RendererMeshStorage::MeshletFuncs &f = RendererMeshStorage::meshlet_funcs;

	uint32_t offsets[RSE::ARRAY_MAX];
	uint32_t vertex_stride = 0;
	uint32_t normal_stride = 0;
	uint32_t attrib_stride = 0;
	uint32_t skin_stride = 0;
	RenderingServer::get_singleton()->mesh_surface_make_offsets_from_format(job->format & ~uint64_t(RSE::ARRAY_FORMAT_INDEX), job->vertex_count, 0, offsets, vertex_stride, normal_stride, attrib_stride, skin_stride);

	// Positions as float3 for meshoptimizer: read in place when uncompressed, decoded otherwise.
	const uint8_t *vr = job->vertex_data.ptr();
	LocalVector<float> decoded;
	const float *positions = reinterpret_cast<const float *>(vr + offsets[RSE::ARRAY_VERTEX]);
	size_t position_stride = vertex_stride;
	if (job->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
		decoded.resize(job->vertex_count * 3);
		for (uint32_t i = 0; i < job->vertex_count; i++) {
			const uint16_t *v = reinterpret_cast<const uint16_t *>(vr + i * vertex_stride + offsets[RSE::ARRAY_VERTEX]);
			const Vector3 p = Vector3(v[0] / 65535.0f, v[1] / 65535.0f, v[2] / 65535.0f) * job->aabb.size + job->aabb.position;
			decoded[i * 3 + 0] = p.x;
			decoded[i * 3 + 1] = p.y;
			decoded[i * 3 + 2] = p.z;
		}
		positions = decoded.ptr();
		position_stride = sizeof(float) * 3;
	}

	const bool index_16 = job->vertex_count <= 65536;
	LocalVector<RendererMeshStorage::MeshletDesc> all_meshlets;
	LocalVector<RendererMeshStorage::MeshletBounds> all_bounds;
	LocalVector<uint32_t> all_vertices;
	LocalVector<uint32_t> all_triangles;
	LocalVector<uint32_t> all_places;

	LocalVector<uint32_t> indices;
	LocalVector<RendererMeshStorage::MeshletDesc> meshlets;
	LocalVector<uint32_t> meshlet_vertices;
	LocalVector<uint8_t> meshlet_triangles;

	const uint32_t level_count = 1 + job->lod_index_data.size();
	for (uint32_t level = 0; level < level_count; level++) {
		const Vector<uint8_t> &data = level == 0 ? job->index_data : job->lod_index_data[level - 1];
		if ((level > 0 && data.is_empty()) || (level < job->heavy_levels.size() && job->heavy_levels[level])) {
			job->lod_offsets.push_back(all_meshlets.size());
			job->lod_counts.push_back(0);
			job->lod_edges.push_back(0.0f);
			continue;
		}
		if (data.is_empty()) {
			indices.resize(job->vertex_count - job->vertex_count % 3);
			for (uint32_t i = 0; i < indices.size(); i++) {
				indices[i] = i;
			}
		} else if (index_16) {
			const uint16_t *src = reinterpret_cast<const uint16_t *>(data.ptr());
			indices.resize(data.size() / 2);
			for (uint32_t i = 0; i < indices.size(); i++) {
				indices[i] = src[i];
			}
		} else {
			indices.resize(data.size() / 4);
			memcpy(indices.ptr(), data.ptr(), indices.size() * 4);
		}
		indices.resize(indices.size() - indices.size() % 3);

		const size_t max_meshlets = f.build_bound(indices.size(), MESHLET_MAX_VERTICES, MESHLET_MAX_TRIANGLES);
		meshlets.resize(max_meshlets);
		meshlet_vertices.resize(indices.size());
		meshlet_triangles.resize(indices.size());
		const size_t count = indices.is_empty() ? 0 : f.build(meshlets.ptr(), meshlet_vertices.ptr(), meshlet_triangles.ptr(), indices.ptr(), indices.size(), positions, job->vertex_count, position_stride, MESHLET_MAX_VERTICES, MESHLET_MAX_TRIANGLES, MESHLET_CONE_WEIGHT);

		// The meshlets reorder the triangles and may turn their corners round.
		HashMap<MeshletTriangle, uint32_t, MeshletTriangle> place_of;
		if (job->places) {
			place_of.reserve(indices.size() / 3);
			for (uint32_t t = 0; t < indices.size(); t += 3) {
				place_of.insert(MeshletTriangle(indices[t], indices[t + 1], indices[t + 2]), t / 3); // Two alike cover the same pixels.
			}
		}

		job->lod_offsets.push_back(all_meshlets.size());
		job->lod_counts.push_back(uint32_t(count));
		double edges = 0.0;
		for (uint32_t t = 0; t + 2 < indices.size(); t += 3) {
			float longest = 0.0f;
			for (uint32_t c = 0; c < 3; c++) {
				const float *a = reinterpret_cast<const float *>(reinterpret_cast<const uint8_t *>(positions) + indices[t + c] * position_stride);
				const float *b = reinterpret_cast<const float *>(reinterpret_cast<const uint8_t *>(positions) + indices[t + (c + 1) % 3] * position_stride);
				longest = MAX(longest, (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
			}
			edges += Math::sqrt(longest);
		}
		job->lod_edges.push_back(float(edges / MAX(indices.size() / 3, 1u)));
		for (size_t m = 0; m < count; m++) {
			RendererMeshStorage::MeshletDesc d = meshlets[m];
			uint32_t *mv = meshlet_vertices.ptr() + d.vertex_offset;
			uint8_t *mt = meshlet_triangles.ptr() + d.triangle_offset;
			f.optimize(mv, mt, d.triangle_count, d.vertex_count);
			all_bounds.push_back(f.bounds(mv, mt, d.triangle_count, positions, job->vertex_count, position_stride));

			RendererMeshStorage::MeshletDesc out;
			out.vertex_offset = all_vertices.size();
			out.triangle_offset = all_triangles.size();
			out.vertex_count = d.vertex_count;
			out.triangle_count = d.triangle_count;
			all_meshlets.push_back(out);
			for (uint32_t v = 0; v < d.vertex_count; v++) {
				all_vertices.push_back(mv[v]);
			}
			for (uint32_t t = 0; t < d.triangle_count; t++) {
				all_triangles.push_back(uint32_t(mt[t * 3 + 0]) | (uint32_t(mt[t * 3 + 1]) << 8) | (uint32_t(mt[t * 3 + 2]) << 16));
				if (job->places) {
					const uint32_t *place = place_of.getptr(MeshletTriangle(mv[mt[t * 3 + 0]], mv[mt[t * 3 + 1]], mv[mt[t * 3 + 2]]));
					all_places.push_back(place ? *place : 0);
				}
			}
		}
	}

	const uint32_t vertex_base = MESHLET_HEADER_WORDS + all_meshlets.size() * MESHLET_RECORD_WORDS;
	const uint32_t triangle_base = vertex_base + all_vertices.size();
	job->words.resize(triangle_base + all_triangles.size() + all_places.size());
	uint32_t *w = job->words.ptr();
	for (uint32_t m = 0; m < all_meshlets.size(); m++) {
		const RendererMeshStorage::MeshletBounds &b = all_bounds[m];
		const RendererMeshStorage::MeshletDesc &d = all_meshlets[m];
		uint32_t *r = w + MESHLET_HEADER_WORDS + m * MESHLET_RECORD_WORDS;
		memcpy(r, b.center, sizeof(float) * 3);
		memcpy(r + 3, &b.radius, sizeof(float));
		r[4] = uint32_t(uint8_t(b.cone_axis_s8[0])) | (uint32_t(uint8_t(b.cone_axis_s8[1])) << 8) | (uint32_t(uint8_t(b.cone_axis_s8[2])) << 16) | (uint32_t(uint8_t(b.cone_cutoff_s8)) << 24);
		r[5] = vertex_base + d.vertex_offset;
		r[6] = triangle_base + d.triangle_offset;
		r[7] = d.vertex_count | (d.triangle_count << 8);
	}
	// Header, but for the buffer addresses (filled in at upload).
	mesh_fetch_header(job->format, job->vertex_count, w);
	if (all_places.size()) {
		w[15] = all_triangles.size();
		memcpy(w + triangle_base + all_triangles.size(), all_places.ptr(), all_places.size() * 4);
	}
	if (all_vertices.size()) {
		memcpy(w + vertex_base, all_vertices.ptr(), all_vertices.size() * 4);
	}
	if (all_triangles.size()) {
		memcpy(w + triangle_base, all_triangles.ptr(), all_triangles.size() * 4);
	}

	// The source data is no longer needed; drop the references on the worker.
	job->vertex_data = Vector<uint8_t>();
	job->index_data = Vector<uint8_t>();
	job->lod_index_data.clear();
}

void MeshStorage::_meshlets_request(Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data) {
	if (!meshlets_enabled || RendererMeshStorage::meshlet_funcs.build == nullptr) {
		return;
	}
	// Static triangle meshes only: skinned and blend-shape surfaces deform on the GPU and keep the vertex path.
	if (p_data.primitive != RSE::PRIMITIVE_TRIANGLES || p_data.vertex_count == 0 || p_data.skin_data.size() || p_surface->blend_shape_buffer.is_valid() || (p_data.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || !(p_data.format & RSE::ARRAY_FORMAT_VERTEX)) {
		return;
	}

	MeshletJob *job = memnew(MeshletJob);
	job->format = p_data.format;
	job->vertex_count = p_data.vertex_count;
	job->aabb = p_data.aabb;
	job->vertex_data = p_data.vertex_data;
	job->index_data = p_data.index_data;
	job->places = compute_raster_camera;
	for (int i = 0; i < p_data.lods.size(); i++) {
		job->lod_index_data.push_back(p_data.lods[i].index_data);
	}
	// Queued, not started: meshlets_process() starts it once the surface has lived MESHLET_SETTLE_FRAMES, a few at
	// a time, so surfaces rebuilt every few frames (streamed terrain chunks) never build and the pool keeps room.
	p_surface->meshlet_job = job;
	meshlet_queue.push_back(p_surface);
}

void MeshStorage::mesh_surface_want_meshlets(void *p_surface) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	if (!compute_raster_enabled || meshlets_enabled || s->meshlets_off || s->meshlet_job || s->meshlet_address != 0 || RendererMeshStorage::meshlet_funcs.build == nullptr) {
		return;
	}
	// As _meshlets_request().
	if (s->primitive != RSE::PRIMITIVE_TRIANGLES || s->vertex_count == 0 || s->skin_buffer.is_valid() || s->blend_shape_buffer.is_valid() || (s->format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || !(s->format & RSE::ARRAY_FORMAT_VERTEX)) {
		s->meshlets_off = true;
		return;
	}
	// The coarser levels of a mesh whose finest is too heavy are still drawn in compute.
	LocalVector<bool> heavy_levels;
	bool light = false;
	for (uint32_t level = 0; level <= s->lod_count; level++) {
		const uint32_t indices = level > 0 ? s->lods[level - 1].index_count : (s->index_count > 0 ? s->index_count : s->vertex_count);
		heavy_levels.push_back(indices / 3 > MESHLET_COMPUTE_RASTER_MAX_TRIANGLES);
		light = light || !heavy_levels[level];
	}
	if (!light) {
		s->meshlets_off = true;
		return;
	}
	MeshletJob *job = memnew(MeshletJob);
	job->format = s->format;
	job->vertex_count = s->vertex_count;
	job->aabb = s->aabb;
	job->places = compute_raster_camera;
	job->heavy_levels = heavy_levels;
	job->wants_read = true;
	s->meshlet_job = job;
	meshlet_queue.push_back(s);
}

// Fills the job of a surface asked for late: from the host bytes geometry streaming keeps, or read back from the GPU
// over the next frames (meshlet_reads). False when it can't be.
bool MeshStorage::_meshlets_read(Mesh::Surface *p_surface) {
	MeshletJob *job = p_surface->meshlet_job;
	job->wants_read = false;
	job->lod_index_data.resize(p_surface->lod_count);
	if (p_surface->buffer_host) {
		const BufferHost *host = p_surface->buffer_host;
		job->vertex_data = host->vertex;
		job->index_data = host->index;
		for (uint32_t i = 0; i < p_surface->lod_count && i < host->lods.size(); i++) {
			job->lod_index_data.write[i] = host->lods[i];
		}
		return true;
	}
	if (p_surface->vertex_buffer.is_null()) {
		return false;
	}
	job->read_id = ++meshlet_read_id;
	job->surface = p_surface;
	meshlet_reads[job->read_id] = job;
	RD *rd = RD::get_singleton();
	job->reads_left = 1; // Until every read is asked for.
	const auto read = [&](RID p_buffer, uint32_t p_bytes, int p_part) {
		if (p_buffer.is_null() || p_bytes == 0) {
			return true;
		}
		job->reads_left++;
		return rd->buffer_get_data_async(p_buffer, callable_mp_static(&MeshStorage::_on_meshlets_read).bind(job->read_id, p_part), 0, p_bytes) == OK;
	};
	bool ok = read(p_surface->vertex_buffer, p_surface->vertex_buffer_size, -2) && (job->heavy_levels[0] || read(p_surface->index_buffer, p_surface->index_buffer_size, -1));
	for (uint32_t i = 0; ok && i < p_surface->lod_count; i++) {
		ok = job->heavy_levels[i + 1] || read(p_surface->lods[i].index_buffer, p_surface->lods[i].index_buffer_size, int(i));
	}
	job->reads_left--;
	if (!ok) {
		meshlet_reads.erase(job->read_id);
		job->read_id = 0;
	}
	return ok;
}

void MeshStorage::_on_meshlets_read(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part) {
	MeshStorage *storage = get_singleton();
	MeshletJob **found = storage ? storage->meshlet_reads.getptr(p_id) : nullptr;
	if (!found) {
		return; // Its surface went meanwhile.
	}
	MeshletJob *job = *found;
	if (p_part == -2) {
		job->vertex_data = p_data;
	} else if (p_part == -1) {
		job->index_data = p_data;
	} else {
		job->lod_index_data.write[p_part] = p_data;
	}
	if (--job->reads_left == 0) {
		storage->meshlet_reads.erase(p_id);
		job->read_id = 0;
		storage->meshlet_queue.push_back(static_cast<Mesh::Surface *>(job->surface)); // It settled before the read.
	}
}

void MeshStorage::mesh_surface_want_cluster_meshlets(void *p_surface) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	if (!compute_raster_enabled || cluster_builds_draw_only || s->cluster_meshlets_off || s->cluster_meshlet_job || s->cluster_level_count == 0 || s->cluster_levels[0].meshlets.is_valid()) {
		return;
	}
	ClusterMeshletJob *job = memnew(ClusterMeshletJob);
	job->id = ++cluster_meshlet_id;
	job->surface = s;
	job->format = s->format;
	job->vertex_count = s->vertex_count;
	job->index_16 = s->cluster_index_16;
	job->levels.resize(s->cluster_level_count);
	for (uint32_t l = 0; l < s->cluster_level_count; l++) {
		job->levels[l].count = s->cluster_levels[l].count;
	}
	s->cluster_meshlet_job = job;
	cluster_meshlet_jobs.push_back(job);
}

// The clusters' triangles and rows back from the GPU, over the next frames.
bool MeshStorage::_cluster_meshlets_read(ClusterMeshletJob *p_job) {
	const Mesh::Surface *s = static_cast<const Mesh::Surface *>(p_job->surface);
	p_job->read = true;
	p_job->reads_left = 1; // Until every read is asked for.
	const auto read = [&](RID p_buffer, uint32_t p_bytes, uint32_t p_level, bool p_rows) {
		if (p_buffer.is_null() || p_bytes == 0) {
			return false;
		}
		p_job->reads_left++;
		return RD::get_singleton()->buffer_get_data_async(p_buffer, callable_mp_static(&MeshStorage::_on_cluster_meshlets_read).bind(p_job->id, int(p_level), p_rows), 0, p_bytes) == OK;
	};
	bool ok = true;
	for (uint32_t l = 0; ok && l < p_job->levels.size(); l++) {
		const Mesh::Surface::ClusterLevel &cl = s->cluster_levels[l];
		ok = read(cl.table, (ClusterPack::HEADER_WORDS + cl.count * ClusterPack::ROW_WORDS) * sizeof(uint32_t), l, true);
		if (!ok) {
			break;
		}
		if (!cl.own_indices) {
			ok = read(cl.index_buffer, cl.index_count * (cl.index_16 ? 2 : 4), l, false);
		} else if (const BufferHost *host = s->buffer_host) {
			ok = l == 0 || l - 1 < host->lods.size();
			if (ok) {
				p_job->levels[l].indices = l == 0 ? host->index : host->lods[l - 1];
			}
		} else if (l == 0) {
			ok = read(s->index_buffer, s->index_buffer_size, l, false);
		} else {
			ok = l - 1 < s->lod_count && read(s->lods[l - 1].index_buffer, s->lods[l - 1].index_buffer_size, l, false);
		}
	}
	p_job->reads_left--;
	return ok;
}

void MeshStorage::_on_cluster_meshlets_read(const Vector<uint8_t> &p_data, uint64_t p_id, int p_level, bool p_rows) {
	MeshStorage *storage = get_singleton();
	if (!storage) {
		return;
	}
	for (ClusterMeshletJob *job : storage->cluster_meshlet_jobs) {
		if (job->id == p_id) {
			(p_rows ? job->levels[p_level].rows : job->levels[p_level].indices) = p_data;
			job->reads_left--;
			return;
		}
	}
}

void MeshStorage::_cluster_meshlets_build_job(void *p_job) {
	ClusterMeshletJob *job = static_cast<ClusterMeshletJob *>(p_job);
	for (ClusterMeshletJob::Level &level : job->levels) {
		level.table = cluster_meshlets(job->format, job->vertex_count, level.indices, job->index_16, level.rows, level.count, level.words);
		level.indices = Vector<uint8_t>();
		level.rows = Vector<uint8_t>();
	}
}

// Its clusters go: so does what waits for them. A build that runs finishes on its worker.
void MeshStorage::_cluster_meshlets_drop(Mesh::Surface *p_surface) {
	ClusterMeshletJob *job = p_surface->cluster_meshlet_job;
	p_surface->cluster_meshlet_job = nullptr;
	p_surface->cluster_meshlets_off = false;
	if (!job) {
		return;
	}
	job->surface = nullptr;
	if (job->task == WorkerThreadPool::INVALID_TASK_ID) {
		cluster_meshlet_jobs.erase(job);
		memdelete(job);
	}
}

void MeshStorage::_cluster_meshlets_process() {
	RD *rd = RD::get_singleton();
	const bool cpu_device = rd->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	const uint32_t running_max = cpu_device ? UINT32_MAX : MAX(1, int(WorkerThreadPool::get_singleton()->get_thread_count() * 0.3f));
	uint32_t running = 0;
	for (const ClusterMeshletJob *job : cluster_meshlet_jobs) {
		running += job->task != WorkerThreadPool::INVALID_TASK_ID;
	}
	uint64_t read_bytes = 0;
	uint32_t kept = 0;
	for (uint32_t i = 0; i < cluster_meshlet_jobs.size(); i++) {
		ClusterMeshletJob *job = cluster_meshlet_jobs[i];
		Mesh::Surface *s = static_cast<Mesh::Surface *>(job->surface);
		bool done = false;
		if (job->task != WorkerThreadPool::INVALID_TASK_ID) {
			done = WorkerThreadPool::get_singleton()->is_task_completed(job->task);
			if (done) {
				WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
			}
			for (uint32_t l = 0; done && s && l < job->levels.size(); l++) {
				ClusterMeshletJob::Level &level = job->levels[l];
				if (level.table == 0) {
					continue;
				}
				const uint64_t addresses[2] = { s->vertex_buffer.is_valid() ? rd->buffer_get_device_address(s->vertex_buffer) : 0, s->attribute_buffer.is_valid() ? rd->buffer_get_device_address(s->attribute_buffer) : 0 };
				for (uint32_t a = 0; a < 2; a++) {
					level.words[a * 2] = uint32_t(addresses[a]);
					level.words[a * 2 + 1] = uint32_t(addresses[a] >> 32);
				}
				BitField<RD::BufferCreationBits> bits = 0;
				bits.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
				Mesh::Surface::ClusterLevel &cl = s->cluster_levels[l];
				cl.meshlets = rd->storage_buffer_create(level.words.size() * sizeof(uint32_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(level.words.ptr()), level.words.size() * sizeof(uint32_t)), 0, bits);
				cl.meshlets_table = level.table;
				rd->set_resource_name(cl.meshlets, "Mesh cluster meshlets");
			}
		} else if (!job->read) {
			if (read_bytes < MESHLET_READ_BYTES || cpu_device) {
				for (uint32_t l = 0; l < job->levels.size(); l++) {
					read_bytes += s->cluster_levels[l].index_count * (job->index_16 ? 2 : 4);
				}
				done = !_cluster_meshlets_read(job);
			}
		} else if (job->reads_left == 0 && running < running_max) {
			job->task = WorkerThreadPool::get_singleton()->add_native_task(&MeshStorage::_cluster_meshlets_build_job, job, false, "Build cluster meshlets");
			running++;
		}
		if (!done) {
			cluster_meshlet_jobs[kept++] = job;
			continue;
		}
		if (s) {
			s->cluster_meshlet_job = nullptr;
			s->cluster_meshlets_off = s->cluster_levels[0].meshlets.is_null();
		}
		memdelete(job);
	}
	cluster_meshlet_jobs.resize(kept);
}

void MeshStorage::_meshlets_drop(Mesh::Surface *p_surface) {
	MeshletJob *job = p_surface->meshlet_job;
	if (job) {
		p_surface->meshlet_job = nullptr;
		if (job->read_id != 0) {
			meshlet_reads.erase(job->read_id);
			memdelete(job);
		} else if (job->task == WorkerThreadPool::INVALID_TASK_ID) {
			meshlet_queue.erase(p_surface);
			memdelete(job);
		} else {
			meshlet_pending.erase(p_surface);
			// Never wait on the render thread for a build whose result is no longer wanted: it finishes on its
			// worker and meshlets_process() frees it.
			meshlet_orphans.push_back(job);
		}
	}
	if (p_surface->meshlet_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_surface->meshlet_buffer);
		p_surface->meshlet_buffer = RID();
	}
	p_surface->meshlet_address = 0;
	p_surface->meshlet_lods.clear();
}

void MeshStorage::_meshlets_free_all() {
	while (meshlet_queue.size()) {
		_meshlets_drop(meshlet_queue[meshlet_queue.size() - 1]);
	}
	while (!meshlet_reads.is_empty()) {
		_meshlets_drop(static_cast<Mesh::Surface *>(meshlet_reads.begin()->value->surface));
	}
	while (meshlet_pending.size()) {
		_meshlets_drop(meshlet_pending[meshlet_pending.size() - 1]);
	}
	for (MeshletJob *job : meshlet_orphans) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		memdelete(job);
	}
	meshlet_orphans.clear();
	for (ClusterMeshletJob *job : cluster_meshlet_jobs) {
		if (job->surface) {
			static_cast<Mesh::Surface *>(job->surface)->cluster_meshlet_job = nullptr;
		}
		if (job->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		}
		memdelete(job);
	}
	cluster_meshlet_jobs.clear();
}

void MeshStorage::meshlets_process() {
	_cluster_meshlets_process();
	for (uint32_t i = 0; i < meshlet_orphans.size();) {
		if (!WorkerThreadPool::get_singleton()->is_task_completed(meshlet_orphans[i]->task)) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(meshlet_orphans[i]->task);
		memdelete(meshlet_orphans[i]);
		meshlet_orphans.remove_at_unordered(i);
	}
	for (uint32_t i = 0; i < meshlet_pending.size();) {
		Mesh::Surface *s = meshlet_pending[i];
		MeshletJob *job = s->meshlet_job;
		if (!WorkerThreadPool::get_singleton()->is_task_completed(job->task)) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		const bool bda = RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS);
		if (job->words.size() && bda) {
			BitField<RD::BufferCreationBits> bits = 0;
			bits.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			const uint64_t vertex_address = s->vertex_buffer.is_valid() ? RD::get_singleton()->buffer_get_device_address(s->vertex_buffer) : 0;
			const uint64_t attribute_address = s->attribute_buffer.is_valid() ? RD::get_singleton()->buffer_get_device_address(s->attribute_buffer) : 0;
			job->words[0] = uint32_t(vertex_address);
			job->words[1] = uint32_t(vertex_address >> 32);
			job->words[2] = uint32_t(attribute_address);
			job->words[3] = uint32_t(attribute_address >> 32);
			s->meshlet_buffer = RD::get_singleton()->storage_buffer_create(job->words.size() * 4, Span<uint8_t>(reinterpret_cast<const uint8_t *>(job->words.ptr()), job->words.size() * 4), 0, bits);
			RD::get_singleton()->set_resource_name(s->meshlet_buffer, "Mesh meshlets"); // RD_MEMORY_REPORT groups them by name.
			s->meshlet_address = RD::get_singleton()->buffer_get_device_address(s->meshlet_buffer);
			s->meshlet_lods.resize(job->lod_offsets.size());
			for (uint32_t l = 0; l < job->lod_offsets.size(); l++) {
				s->meshlet_lods[l].offset = job->lod_offsets[l];
				s->meshlet_lods[l].count = job->lod_counts[l];
				s->meshlet_lods[l].edge = job->lod_edges[l];
				if (job->lod_counts[l] > 0) {
					const uint32_t counts = job->words[MESHLET_HEADER_WORDS + job->lod_offsets[l] * MESHLET_RECORD_WORDS + 7];
					s->meshlet_lods[l].vertices = counts & 0xFF;
					s->meshlet_lods[l].triangles = (counts >> 8) & 0xFF;
				}
			}
		}
		s->meshlets_off = s->meshlet_address == 0; // Nothing to build: not asked for again.
		memdelete(job);
		s->meshlet_job = nullptr;
		meshlet_pending.remove_at_unordered(i);
	}

	// Start settled surfaces' builds, oldest first, as many at once as the pool runs low-priority tasks (as cluster
	// builds do): a wait on the render thread for any other task then never sits behind a backlog of builds.
	// On a CPU device, whose frames take seconds, all of them at once.
	const bool cpu_device = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	const uint32_t running_max = cpu_device ? UINT32_MAX : MAX(1, int(WorkerThreadPool::get_singleton()->get_thread_count() * 0.3f));
	uint64_t read_bytes = 0;
	uint32_t kept = 0;
	for (uint32_t i = 0; i < meshlet_queue.size(); i++) {
		Mesh::Surface *s = meshlet_queue[i];
		MeshletJob *job = s->meshlet_job;
		if (job->queued_frames < MESHLET_SETTLE_FRAMES) {
			job->queued_frames++;
		}
		if (job->wants_read) {
			if (job->queued_frames < MESHLET_SETTLE_FRAMES || (read_bytes >= MESHLET_READ_BYTES && !cpu_device)) {
				meshlet_queue[kept++] = s;
				continue;
			}
			read_bytes += s->vertex_buffer_size + s->index_buffer_size * 2;
			if (!_meshlets_read(s)) {
				s->meshlet_job = nullptr;
				s->meshlets_off = true;
				memdelete(job);
				continue;
			}
			if (job->read_id != 0) {
				continue; // Back in the queue once it is read.
			}
		}
		if (job->queued_frames >= MESHLET_SETTLE_FRAMES && meshlet_pending.size() + meshlet_orphans.size() < running_max) {
			job->task = WorkerThreadPool::get_singleton()->add_native_task(&MeshStorage::_meshlets_build_job, job, false, "Build meshlets");
			meshlet_pending.push_back(s);
		} else {
			meshlet_queue[kept++] = s;
		}
	}
	meshlet_queue.resize(kept);
}

} // namespace RendererRD
