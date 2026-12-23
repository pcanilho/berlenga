/**************************************************************************/
/*  hlod_3d.h                                                             */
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
	bool occluders = true;
	real_t occluder_min_size = 4.0;
	real_t occluder_error = 0.1;
	String bake_path;
	// Impostor kinds (docs/ideas/impostors-hlod.md): compact, heavy meshes (trees, dense rocks) join level 0 as one
	// MultiMesh of octahedral impostors per cell and kind, raster only; the path tracer gets the meshes themselves.
	bool impostors = true;
	real_t impostor_max_size = 64.0;
	int impostor_min_triangles = 1000;
	int impostor_frames = 8;
	bool impostor_fade = true; // originals fade out over their impostor node (VISIBILITY_RANGE_FADE_DEPENDENCIES)

	Node3D *root = nullptr; // "HLODCells": what bake() made
	Dictionary stats;

	struct Source {
		GeometryInstance3D *node = nullptr;
		Ref<Mesh> mesh;
		LocalVector<Transform3D> xforms; // global, one per instance (a MultiMesh's records)
		LocalVector<Color> colors; // one per instance: a MultiMesh's instance colours, else empty
		AABB aabb; // global
		bool cutout = false; // any surface alpha-tested or transparent: keeps its own shadow, no hull
		bool casts = true; // throws a shadow (GeometryInstance3D.cast_shadow): its stand-in throws one only if it does
		bool original = true; // one of the placed meshes, not a cell's stand-in
		bool shared = false; // its mesh is placed many times (keep_instanced): left to the renderer's instancing at level 0
		bool hull_only = false; // a finer cell's hull node: only hung on the coarser cell
		int kind = -1; // its impostor kind (level 0 draws it as impostors), or -1
		PackedVector3Array hull_vertices; // global: a finer cell's hulls, passed up the levels
		PackedInt32Array hull_indices;
	};
	// What one stand-in of a cell holds: solid parts (their shadow may come from the hulls), parts with a cut-out or a
	// shader of their own (they keep their own shadow, no hull), and parts of sources that throw no shadow.
	enum PartGroup {
		PART_OPAQUE,
		PART_CUTOUT,
		PART_UNSHADOWED,
	};
	static PartGroup _group_of(const Source &p_source) { return !p_source.casts ? PART_UNSHADOWED : (p_source.cutout ? PART_CUTOUT : PART_OPAQUE); }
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
		PartGroup group = PART_OPAQUE;
	};
	struct Cell {
		Vector3 origin;
		HashMap<Material *, int> part_of; // of each group, by material
		HashMap<Material *, int> cutout_part_of;
		HashMap<Material *, int> unshadowed_part_of;
		LocalVector<Part> parts;
		PackedVector3Array hull_vertices;
		PackedInt32Array hull_indices;
		LocalVector<GeometryInstance3D *> children; // originals (level 0) or finer cells' nodes
		// Sources to merge, appended only while the cell is built and freed after (one cell's geometry in memory at a
		// time, as each HLOD actor is built from its own children alone).
		LocalVector<Pair<const Source *, uint32_t>> pending; // the source and which of its instances
		AABB aabb;
		bool has_aabb = false;
	};

	struct ImpostorKind {
		Ref<Mesh> mesh; // the original
		Ref<Mesh> impostor;
		real_t radius = 0.0; // of the mesh's box, unscaled
		real_t scale_min = 1.0; // over its instances
		real_t scale_max = 1.0;
		real_t begin = 0.0; // where its impostor is under error_pixels: its frame texel at most error_at(begin)
		real_t end = 0.0; // where it is under half a pixel
		int frame_size = 64;
	};
	struct ImpostorCell {
		int kind = -1;
		bool casts = true;
		Vector3 origin;
		LocalVector<Transform3D> xforms; // global
		LocalVector<Color> colors; // one per instance once any source has instance colours, else empty
		LocalVector<GeometryInstance3D *> children;
	};
	// Runtime: the impostor nodes bake() made (or a loaded scene holds), swapped to their meshes while path traced.
	LocalVector<ObjectID> impostor_nodes;
	bool impostors_traced = false;
	bool impostors_found = false;
	double impostor_check = 0.0;
	// Runtime motion bounds (GeometryInstance3D.vertex_motion_bound) of the plants this node places, as
	// VegetationField3D gives its own cells: with a bound, the path tracer traces a far swaying plant rigid at its
	// far levels and planes (plant-assemblies.md step 7c) instead of capturing it whole, and cached shadows keep it.
	// Impostor nodes and the originals hung on them, set twice a second, never in the editor (scenes keep -1).
	double motion_bound_clock = 0.0;
	float motion_bound_speed = -1.0f;
	float motion_bound_response = 1.0f;
	bool motion_nodes_found = false;
	LocalVector<ObjectID> motion_originals; // originals hung on impostor nodes whose bound was unknown (-1)
	HashMap<ObjectID, float> motion_offsets; // by mesh, at motion_bound_speed
	HashMap<ObjectID, float> motion_node_scales; // by impostor node: its largest record scale
	void _motion_bound_step(double p_delta);

	static int _triangle_count(const Ref<Mesh> &p_mesh);
	bool _impostor_candidate(const Source &p_source) const;
	static uint64_t _mesh_hash(const Ref<Mesh> &p_mesh, int p_frames, int p_size);
	Ref<Mesh> _impostor_for(const Ref<Mesh> &p_mesh, int p_size, int &r_cached);
	bool _path_traced() const;
	void _find_impostor_nodes();
	void _show_impostors(bool p_traced);
	Dictionary _make_impostor_nodes(Node3D *p_root, Node *p_owner, LocalVector<ImpostorKind> &r_kinds, HashMap<Vector3i, ImpostorCell> &r_cells);

	void _collect(Node *p_node, LocalVector<Source> &r_sources, int &r_skipped);
	static Ref<Material> _surface_material(GeometryInstance3D *p_node, const Ref<Mesh> &p_mesh, int p_surface);
	static Array _simplify_part(const Part &p_part, real_t p_error, bool p_tangents);
	static LocalVector<Array> _reduced_surfaces(const Ref<Mesh> &p_mesh, real_t p_error);
	void _append(Cell &r_cell, const Source &p_source, uint32_t p_instance, HashMap<Mesh *, LocalVector<Array>> &r_arrays);
	void _append_hull(Cell &r_cell, const Source &p_source, const Transform3D &p_xform, HashMap<Mesh *, Geometry3D::MeshData> &r_hulls);
	Ref<ArrayMesh> _build(Cell &r_cell, PartGroup p_group, real_t p_error, int64_t &r_triangles_in, int64_t &r_triangles_out, LocalVector<int> *r_made = nullptr);
	// A cell's stand-in: from bake_path when its inputs' hash matches the saved one, else built (and saved there).
	Ref<ArrayMesh> _stand_in(Cell &r_cell, PartGroup p_group, real_t p_error, const String &p_file, int64_t &r_triangles_in, int64_t &r_triangles_out, int &r_cached);
	static uint64_t _parts_hash(const Cell &p_cell, PartGroup p_group, real_t p_error);
	void _save(const Ref<Resource> &p_res, const String &p_file, uint64_t p_hash);
	Ref<Resource> _load(const String &p_file, uint64_t p_hash);
	// Occluders per cell (Godot's occluder bake, per cell): the opaque surfaces of the originals at least
	// occluder_min_size across, simplified to occluder_error.
	int _bake_occluders(const LocalVector<Source> &p_sources, Node *p_owner);

protected:
	void _notification(int p_what);
	static void _bind_methods();
	// For WorldPartition3D: the node bake() made (null before), and whether bake() hung p_node on a stand-in.
	Node3D *_get_cells_root() const { return root; }
	static bool _is_hung(const Node *p_node);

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
	void set_occluders(bool p_enable) { occluders = p_enable; }
	bool is_occluders() const { return occluders; }
	void set_occluder_min_size(real_t p_size) { occluder_min_size = MAX(p_size, (real_t)0.0); }
	real_t get_occluder_min_size() const { return occluder_min_size; }
	void set_occluder_error(real_t p_error) { occluder_error = MAX(p_error, (real_t)0.0); }
	real_t get_occluder_error() const { return occluder_error; }
	void set_bake_path(const String &p_path) { bake_path = p_path; }
	String get_bake_path() const { return bake_path; }
	void set_keep_instanced(int p_count);
	int get_keep_instanced() const { return keep_instanced; }
	void set_impostors(bool p_enable) { impostors = p_enable; }
	bool is_impostors() const { return impostors; }
	void set_impostor_max_size(real_t p_size) { impostor_max_size = MAX(p_size, (real_t)0.0); }
	real_t get_impostor_max_size() const { return impostor_max_size; }
	void set_impostor_min_triangles(int p_count) { impostor_min_triangles = MAX(p_count, 0); }
	int get_impostor_min_triangles() const { return impostor_min_triangles; }
	void set_impostor_frames(int p_frames) { impostor_frames = CLAMP(p_frames, 2, 32); }
	int get_impostor_frames() const { return impostor_frames; }
	void set_impostor_fade(bool p_enable) { impostor_fade = p_enable; }
	bool is_impostor_fade() const { return impostor_fade; }
	// Whether the impostor nodes draw the meshes themselves now (the viewport path traces).
	bool is_impostors_traced() const { return impostors_traced; }

	// The geometric error (metres) a stand-in may have at p_distance: error_pixels at 2160 lines through 60 degrees.
	real_t error_at(real_t p_distance) const;

	Dictionary bake();
	void clear();
	Dictionary get_stats() const { return stats; }
};
