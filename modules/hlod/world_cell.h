/**************************************************************************/
/*  world_cell.h                                                          */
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

#include "core/io/resource.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/packed_scene.h"

class Node;
class Node3D;

// One streamed cell of a WorldPartition3D (docs/ideas/world-partition.md). Static geometry and static bodies are kept
// as data, not nodes (after Unreal 5.6's Fast Geometry Streaming): at run time their render instances are made on a
// worker and their bodies on the main thread, a slice at a time, with no node. Everything else stays in nodes.
class WorldCell : public Resource {
	GDCLASS(WorldCell, Resource);

public:
	// Per render instance, in inst_ints.
	enum {
		I_BASE, // into bases (Mesh or MultiMesh)
		I_FADE_MODE,
		I_CAST_SHADOW,
		I_SHADOW_RENDERERS,
		I_RT_BLAS_UPDATE,
		I_GI_MODE,
		I_IGNORE_OCCLUSION,
		I_AABB_CENTER,
		I_LAYERS,
		I_PARENT, // index of the visibility parent under the HLOD root, -1 for none
		I_MAT_OVERRIDE, // into materials, -1 for none
		I_MAT_OVERLAY,
		I_SURF_START, // into surface_materials
		I_SURF_COUNT,
		I_COUNT,
	};
	// Per render instance, in inst_floats.
	enum {
		F_BEGIN,
		F_END,
		F_BEGIN_MARGIN,
		F_END_MARGIN,
		F_TRANSPARENCY,
		F_LOD_BIAS,
		F_CULL_MARGIN,
		F_SORTING_OFFSET,
		F_COUNT,
	};
	// Per body: body_ints (layer, mask, first shape, shape count), body_floats (priority, friction, bounce).
	enum {
		B_LAYER,
		B_MASK,
		B_SHAPE_START,
		B_SHAPE_COUNT,
		B_COUNT,
	};
	enum {
		BF_PRIORITY,
		BF_FRICTION,
		BF_BOUNCE,
		BF_COUNT,
	};

	Ref<PackedScene> nodes; // actors that stay nodes
	Ref<PackedScene> restore_scene; // the data actors as they were, for WorldPartition3D.restore() only
	Array bases;
	Array materials;
	Array shapes;
	PackedInt32Array inst_ints;
	PackedFloat32Array inst_floats;
	Array inst_xforms; // in the partition node's space
	PackedInt32Array surface_materials;
	Dictionary custom_aabbs; // instance -> AABB
	Dictionary shader_params; // instance -> {name: value}
	PackedInt32Array body_ints;
	PackedFloat32Array body_floats;
	Array body_xforms;
	PackedInt32Array shape_index; // per body shape: into shapes
	Array shape_xforms; // per body shape, in the body's space
	PackedStringArray body_actors; // the actor each body came from (what a hit reports)
	// A stand-in cell (Unreal's spatially loaded HLOD layers): HLOD root child indices and the meshes they draw while
	// the cell is in. Out, the nodes keep an empty mesh with the same box, so their switch distances stay the same.
	PackedInt32Array stand_in_nodes;
	Array stand_in_meshes;

	int get_instance_count() const { return inst_ints.size() / I_COUNT; }
	int get_body_count() const { return body_ints.size() / B_COUNT; }

	// Partition: whether the actor's whole tree can be data (no scripts, groups or nodes other than plain Node3D,
	// MeshInstance3D, MultiMeshInstance3D, StaticBody3D and CollisionShape3D, every visibility parent a stand-in).
	static bool is_data_actor(Node *p_actor, Node *p_hlod_root, String *r_why = nullptr);
	struct Builder {
		HashMap<Resource *, int> base_of;
		HashMap<Resource *, int> material_of;
		HashMap<Resource *, int> shape_of;
	};
	void add_actor(Node3D *p_actor, const Transform3D &p_to_local, Node *p_hlod_root, Builder &r_builder);

	// Run time, from any thread (RenderingServer queues the calls): the instances, in instance order.
	struct Spawn {
		RID scenario;
		Transform3D xform; // the partition node's global transform
		HashMap<int, RID> parents; // HLOD root child index -> stand-in instance
		ObjectID owner;
		bool visible = true;
		int64_t rt_cell = -1;
		bool rt_hooks = false;
	};
	void create_instances(const Spawn &p_spawn, LocalVector<RID> &r_instances) const;
	// Bodies [p_from, p_to) into r_bodies, out of any space when p_space is null. Made on a worker as a
	// CollisionObject3D makes its body when instantiated there; only joining the space is left to the main thread.
	void create_bodies(int p_from, int p_to, RID p_space, const Transform3D &p_xform, ObjectID p_owner, LocalVector<RID> &r_bodies) const;

	// Bound accessors (storage).
#define WORLD_CELL_PROP(m_type, m_name) \
	void set_##m_name(const m_type &p_value) { m_name = p_value; } \
	m_type get_##m_name() const { return m_name; }
	WORLD_CELL_PROP(Ref<PackedScene>, nodes)
	WORLD_CELL_PROP(Ref<PackedScene>, restore_scene)
	WORLD_CELL_PROP(Array, bases)
	WORLD_CELL_PROP(Array, materials)
	WORLD_CELL_PROP(Array, shapes)
	WORLD_CELL_PROP(PackedInt32Array, inst_ints)
	WORLD_CELL_PROP(PackedFloat32Array, inst_floats)
	WORLD_CELL_PROP(Array, inst_xforms)
	WORLD_CELL_PROP(PackedInt32Array, surface_materials)
	WORLD_CELL_PROP(Dictionary, custom_aabbs)
	WORLD_CELL_PROP(Dictionary, shader_params)
	WORLD_CELL_PROP(PackedInt32Array, body_ints)
	WORLD_CELL_PROP(PackedFloat32Array, body_floats)
	WORLD_CELL_PROP(Array, body_xforms)
	WORLD_CELL_PROP(PackedInt32Array, shape_index)
	WORLD_CELL_PROP(Array, shape_xforms)
	WORLD_CELL_PROP(PackedStringArray, body_actors)
	WORLD_CELL_PROP(PackedInt32Array, stand_in_nodes)
	WORLD_CELL_PROP(Array, stand_in_meshes)
#undef WORLD_CELL_PROP

protected:
	static void _bind_methods();
};
