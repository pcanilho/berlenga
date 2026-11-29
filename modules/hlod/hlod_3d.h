/**************************************************************************/
/*  hlod_3d.h                                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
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

#pragma once

#include "core/math/geometry_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class GeometryInstance3D;
class MeshInstance3D;

// Far stand-ins per cell for any place (docs/ideas/hlod.md): the static meshes under the node merged per cell and
// material, simplified to under a pixel at their switch distance, the originals hung on their cell by
// visibility_parent (Godot's own HLOD switch); cells nest into coarser levels; far levels cast their shadow through
// the convex hulls of what they hold.
class HLOD3D : public Node3D {
	GDCLASS(HLOD3D, Node3D);

	real_t cell_size = 128.0;
	real_t distance = 800.0;
	int levels = 2;
	real_t level_scale = 4.0;
	real_t error_pixels = 1.0;
	bool hull_shadows = true;
	real_t shadow_hull_distance = 1100.0;
	real_t margin = 0.1;
	int keep_instanced = 16;

	Node3D *root = nullptr; // "HLODCells": what bake() made
	Dictionary stats;

	struct Source {
		GeometryInstance3D *node = nullptr;
		Ref<Mesh> mesh;
		LocalVector<Transform3D> xforms; // global, one per instance (a MultiMesh's records)
		AABB aabb; // global
		bool cutout = false; // any surface alpha-tested or transparent: keeps its own shadow, no hull
		bool original = true; // one of the placed meshes, not a cell's stand-in
		bool shared = false; // its mesh is placed many times (keep_instanced): left to the renderer's instancing at level 0
		bool hull_only = false; // a finer cell's hull node: only hung on the coarser cell
		PackedVector3Array hull_vertices; // global: a finer cell's hulls, passed up the levels
		PackedInt32Array hull_indices;
	};
	struct Part {
		// One material's triangles in a cell's frame.
		Ref<Material> material;
		PackedVector3Array vertices;
		PackedVector3Array normals;
		PackedFloat32Array tangents;
		PackedVector2Array uvs;
		PackedVector2Array uv2s;
		PackedColorArray colors;
		PackedInt32Array indices;
		bool has_tangents = true;
		bool has_uv = true;
		bool has_uv2 = true;
		bool has_color = false;
		bool cutout = false;
	};
	struct Cell {
		Vector3 origin;
		HashMap<Material *, int> part_of;
		HashMap<Material *, int> cutout_part_of; // from cutout sources: all their surfaces keep their own shadow
		LocalVector<Part> parts;
		PackedVector3Array hull_vertices;
		PackedInt32Array hull_indices;
		LocalVector<GeometryInstance3D *> children; // originals (level 0) or finer cells' nodes
		AABB aabb;
		bool has_aabb = false;
	};

	void _collect(Node *p_node, LocalVector<Source> &r_sources, int &r_skipped);
	static Ref<Material> _surface_material(GeometryInstance3D *p_node, const Ref<Mesh> &p_mesh, int p_surface);
	void _append(Cell &r_cell, const Source &p_source, const Transform3D &p_xform);
	void _append_hull(Cell &r_cell, const Source &p_source, const Transform3D &p_xform, HashMap<Mesh *, Geometry3D::MeshData> &r_hulls);
	Ref<ArrayMesh> _build(Cell &r_cell, bool p_cutout, real_t p_error, int &r_triangles_in, int &r_triangles_out);

protected:
	static void _bind_methods();

public:
	void set_cell_size(real_t p_size);
	real_t get_cell_size() const { return cell_size; }
	void set_distance(real_t p_distance);
	real_t get_distance() const { return distance; }
	void set_levels(int p_levels);
	int get_levels() const { return levels; }
	void set_level_scale(real_t p_scale);
	real_t get_level_scale() const { return level_scale; }
	void set_error_pixels(real_t p_pixels);
	real_t get_error_pixels() const { return error_pixels; }
	void set_hull_shadows(bool p_enable);
	bool is_hull_shadows() const { return hull_shadows; }
	void set_shadow_hull_distance(real_t p_distance);
	real_t get_shadow_hull_distance() const { return shadow_hull_distance; }
	void set_margin(real_t p_margin);
	real_t get_margin() const { return margin; }
	void set_keep_instanced(int p_count);
	int get_keep_instanced() const { return keep_instanced; }

	// The geometric error (metres) a stand-in may have at p_distance: error_pixels at 2160 lines through 60 degrees.
	real_t error_at(real_t p_distance) const;

	Dictionary bake();
	void clear();
	Dictionary get_stats() const { return stats; }
};
