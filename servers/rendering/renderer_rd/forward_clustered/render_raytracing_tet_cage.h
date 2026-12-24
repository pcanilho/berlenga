/**************************************************************************/
/*  render_raytracing_tet_cage.h                                          */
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

#pragma once

#include "core/math/vector3.h"
#include "core/templates/local_vector.h"

// A tetrahedral cage around a mesh, for ray tracing it animated without a BLAS per instance (Gruen, Benthin, Kern,
// McAllister: Ray Tracing Massive Amounts of Animated Geometry, HPG 2026; docs/ideas/tetrahedral-cages.md).
//
// The mesh's bounds are cut into a regular grid; each cell holding geometry is split into six tetrahedra (Kuhn,
// along the cell's main diagonal, so neighbouring cells' faces match) and every triangle is clipped into the tets it
// crosses. Each tet's pieces (its "micro mesh") get one static BLAS, built in rest pose and shared by every copy of
// the mesh; an animated copy only moves the cage's vertices, and each tet is traced as an instance of its micro mesh
// under the affine map from its rest shape to its moved one.
struct RTTetCage {
	struct Settings {
		uint32_t max_cells_per_axis = 12; // Along the longest side; the paper's tree used 9 x 12 x 9.
		// Coarser grids, down to min_cells_per_axis, until the occupied cells give at most this many triangles per tet
		// (0: always max_cells_per_axis). Every tet is a TLAS instance per copy; the paper's tree has about 700.
		uint32_t triangles_per_tet = 256;
		uint32_t min_cells_per_axis = 6;
		// A coarser level of an existing cage (docs/ideas/cage-lod.md): this grid origin and cell size instead of the
		// ones above, so its corners are corners of the finer grid.
		float forced_cell_size = 0.0f;
		Vector3 forced_origin;
	};

	// Grid.
	Vector3 origin;
	float cell_size = 0.0f;
	uint32_t cells[3] = { 0, 0, 0 };

	// Rest cage: the grid corners the kept tets use, and four corner indices per tet.
	LocalVector<Vector3> cage_vertices;
	LocalVector<uint32_t> tets;
	// Per cage vertex, the nearest mesh vertex: an animated cage vertex takes its vertex() inputs (the paper gives it
	// the nearest vertex's bone weights).
	LocalVector<uint32_t> cage_nearest_vertex;

	// Micro meshes. A piece vertex: its rest position, a source triangle it lies on and its barycentric coordinates
	// there (attributes interpolate from the source triangle). Pieces of any tet and triangle share the vertices they
	// have on the mesh's own vertices and edges, so a cage has about as many vertices as its mesh, not three a triangle.
	LocalVector<Vector3> positions;
	LocalVector<uint32_t> vertex_source_triangle;
	LocalVector<Vector3> vertex_barycentric;
	// Three piece vertices per piece triangle, grouped by tet; each piece triangle keeps its source triangle's winding.
	LocalVector<uint32_t> indices;
	LocalVector<uint32_t> triangle_source; // Source triangle of each piece triangle.
	LocalVector<uint32_t> tet_first_triangle; // Per tet, its first piece triangle; tets_count() + 1 entries.

	uint32_t tet_count() const { return tets.size() / 4; }
	uint32_t piece_triangle_count() const { return indices.size() / 3; }
	bool is_empty() const { return tets.is_empty(); }
};

// Builds the cage of an indexed triangle mesh (p_indices may be null for a non-indexed one). Empty when the mesh has
// no triangle of non-zero area.
RTTetCage rt_build_tet_cage(const Vector3 *p_positions, uint32_t p_vertex_count, const uint32_t *p_indices, uint32_t p_index_count, const RTTetCage::Settings &p_settings = RTTetCage::Settings());

// The barycentric coordinates of p_point in tet p_tet of p_cage's rest cage (they sum to 1).
void rt_tet_cage_barycentric(const RTTetCage &p_cage, uint32_t p_tet, const Vector3 &p_point, float r_lambda[4]);
