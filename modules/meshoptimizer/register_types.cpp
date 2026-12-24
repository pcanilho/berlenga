/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "register_types.h"

#include "scene/resources/surface_tool.h"
#include "servers/rendering/storage/cluster_order.h"
#include "servers/rendering/storage/mesh_storage.h"

#include <thirdparty/meshoptimizer/meshoptimizer.h>

// The renderer's cluster LOD build (clusterlod.h in mesh_storage.cpp) calls these directly. Referencing them here keeps
// their objects when the module library is linked before the servers library (GNU ld resolves archives in order).
size_t (*meshoptimizer_partition_clusters)(unsigned int *, const unsigned int *, size_t, const unsigned int *, size_t, const float *, size_t, size_t, size_t) = meshopt_partitionClusters;
void (*meshoptimizer_spatial_sort_remap)(unsigned int *, const float *, size_t, size_t) = meshopt_spatialSortRemap;
// The same for the cluster build itself (clusterizer.cpp, meshletutils.cpp).
size_t (*meshoptimizer_build_meshlets)(meshopt_Meshlet *, unsigned int *, unsigned char *, const unsigned int *, size_t, const float *, size_t, size_t, size_t, size_t, float) = meshopt_buildMeshlets;
size_t (*meshoptimizer_extract_meshlet_indices)(unsigned int *, unsigned char *, const unsigned int *, size_t) = meshopt_extractMeshletIndices;

static_assert(sizeof(RendererMeshStorage::MeshletDesc) == sizeof(meshopt_Meshlet));
static_assert(sizeof(RendererMeshStorage::MeshletBounds) == sizeof(meshopt_Bounds));

static size_t _meshlet_build(RendererMeshStorage::MeshletDesc *r_meshlets, uint32_t *r_meshlet_vertices, uint8_t *r_meshlet_triangles, const uint32_t *p_indices, size_t p_index_count, const float *p_positions, size_t p_vertex_count, size_t p_stride, size_t p_max_vertices, size_t p_max_triangles, float p_cone_weight) {
	return meshopt_buildMeshlets(reinterpret_cast<meshopt_Meshlet *>(r_meshlets), r_meshlet_vertices, r_meshlet_triangles, p_indices, p_index_count, p_positions, p_vertex_count, p_stride, p_max_vertices, p_max_triangles, p_cone_weight);
}

static void _meshlet_optimize(uint32_t *p_meshlet_vertices, uint8_t *p_meshlet_triangles, size_t p_triangle_count, size_t p_vertex_count) {
	meshopt_optimizeMeshlet(p_meshlet_vertices, p_meshlet_triangles, p_triangle_count, p_vertex_count);
}

static RendererMeshStorage::MeshletBounds _meshlet_bounds(const uint32_t *p_meshlet_vertices, const uint8_t *p_meshlet_triangles, size_t p_triangle_count, const float *p_positions, size_t p_vertex_count, size_t p_stride) {
	const meshopt_Bounds b = meshopt_computeMeshletBounds(p_meshlet_vertices, p_meshlet_triangles, p_triangle_count, p_positions, p_vertex_count, p_stride);
	RendererMeshStorage::MeshletBounds r;
	memcpy(&r, &b, sizeof(r));
	return r;
}

static bool _cluster_order(unsigned int *r_destination, const unsigned int *p_indices, size_t p_index_count, const float *p_positions, size_t p_vertex_count, size_t p_stride) {
	if (p_index_count < 3 || p_index_count % 3 != 0) {
		return false;
	}
	for (size_t i = 0; i < p_index_count; i++) {
		if (p_indices[i] >= p_vertex_count) {
			return false;
		}
	}
	// Degenerate triangles draw nothing and belong to no cluster: they go last.
	LocalVector<unsigned int> solid;
	solid.reserve(p_index_count);
	size_t last = p_index_count;
	for (size_t i = p_index_count; i > 0; i -= 3) {
		const unsigned int *triangle = p_indices + i - 3;
		if (ClusterOrder::is_degenerate(triangle)) {
			last -= 3;
			memcpy(r_destination + last, triangle, sizeof(unsigned int) * 3);
		}
	}
	for (size_t i = 0; i < p_index_count; i += 3) {
		if (!ClusterOrder::is_degenerate(p_indices + i)) {
			solid.push_back(p_indices[i]);
			solid.push_back(p_indices[i + 1]);
			solid.push_back(p_indices[i + 2]);
		}
	}
	if (solid.is_empty()) {
		return false;
	}
	const size_t bound = meshopt_buildMeshletsBound(solid.size(), ClusterOrder::MAX_VERTICES, ClusterOrder::MAX_TRIANGLES);
	LocalVector<meshopt_Meshlet> meshlets;
	meshlets.resize(bound);
	LocalVector<unsigned int> vertices;
	vertices.resize(bound * ClusterOrder::MAX_VERTICES);
	LocalVector<unsigned char> triangles;
	triangles.resize(bound * ClusterOrder::MAX_TRIANGLES * 3);
	const size_t count = meshopt_buildMeshlets(meshlets.ptr(), vertices.ptr(), triangles.ptr(), solid.ptr(), solid.size(), p_positions, p_vertex_count, p_stride, ClusterOrder::MAX_VERTICES, ClusterOrder::MAX_TRIANGLES, ClusterOrder::CONE_WEIGHT);
	size_t at = 0;
	for (size_t m = 0; m < count; m++) {
		const meshopt_Meshlet &meshlet = meshlets[m];
		// Whole-mesh draws read this order too: within a cluster it follows the vertex cache.
		meshopt_optimizeMeshlet(&vertices[meshlet.vertex_offset], &triangles[meshlet.triangle_offset], meshlet.triangle_count, meshlet.vertex_count);
		for (unsigned int t = 0; t < meshlet.triangle_count; t++, at += 3) {
			for (unsigned int k = 0; k < 3; k++) {
				r_destination[at + k] = vertices[meshlet.vertex_offset + triangles[meshlet.triangle_offset + t * 3 + k]];
			}
			ClusterOrder::mark(r_destination + at, t == 0);
		}
	}
	return at == last;
}

void initialize_meshoptimizer_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	SurfaceTool::optimize_vertex_cache_func = meshopt_optimizeVertexCache;
	SurfaceTool::optimize_vertex_fetch_remap_func = meshopt_optimizeVertexFetchRemap;
	SurfaceTool::cluster_order_func = _cluster_order;
	SurfaceTool::simplify_func = meshopt_simplify;
	SurfaceTool::simplify_with_attrib_func = meshopt_simplifyWithAttributes;
	SurfaceTool::simplify_scale_func = meshopt_simplifyScale;
	SurfaceTool::generate_remap_func = meshopt_generateVertexRemap;
	SurfaceTool::remap_vertex_func = meshopt_remapVertexBuffer;
	SurfaceTool::remap_index_func = meshopt_remapIndexBuffer;

	RendererMeshStorage::meshlet_funcs.build_bound = meshopt_buildMeshletsBound;
	RendererMeshStorage::meshlet_funcs.build = _meshlet_build;
	RendererMeshStorage::meshlet_funcs.optimize = _meshlet_optimize;
	RendererMeshStorage::meshlet_funcs.bounds = _meshlet_bounds;
}

void uninitialize_meshoptimizer_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	SurfaceTool::optimize_vertex_cache_func = nullptr;
	SurfaceTool::cluster_order_func = nullptr;
	SurfaceTool::optimize_vertex_fetch_remap_func = nullptr;
	SurfaceTool::simplify_func = nullptr;
	SurfaceTool::simplify_scale_func = nullptr;
	SurfaceTool::generate_remap_func = nullptr;
	SurfaceTool::remap_vertex_func = nullptr;
	SurfaceTool::remap_index_func = nullptr;

	RendererMeshStorage::meshlet_funcs = RendererMeshStorage::MeshletFuncs();
}
