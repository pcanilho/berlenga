/**************************************************************************/
/*  world_partition_3d.cpp                                                */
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

#include "world_partition_3d.h"

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/decal.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/occluder_instance_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/texture.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

#include "modules/terrain_deform/world_progress.h"
#include "modules/world/streaming_source_3d.h"

#include <time.h>

#ifdef TOOLS_ENABLED
#include "editor/editor_interface.h"
#endif

static const char *CELLS_HOLDER = "WorldCells";
static const real_t HELD_BEGIN = 0.001; // a held stand-in's begin: drawn at any distance, so its originals hide

// The ground distance from a point to a rect (0 inside).
static real_t _point_rect_distance(const Vector2 &p_point, const Rect2 &p_rect) {
	const Vector2 q(CLAMP(p_point.x, p_rect.position.x, p_rect.position.x + p_rect.size.x), CLAMP(p_point.y, p_rect.position.y, p_rect.position.y + p_rect.size.y));
	return q.distance_to(p_point);
}

static Vector2 _xz(const Vector3 &p_v) {
	return Vector2(p_v.x, p_v.z);
}

// ---------------------------------------------------------------------------------------------------------------
// Partition.

void WorldPartition3D::_hold_group(GeometryInstance3D *p_primary, HashSet<GeometryInstance3D *> &r_hold) {
	// A stand-in cell is a primary plus its "_shadow", "_cutout" and "_hull" siblings (HLOD3D::bake); those that
	// switch with the primary are held with it.
	r_hold.insert(p_primary);
	Node *parent = p_primary->get_parent();
	if (!parent) {
		return;
	}
	String base = p_primary->get_name();
	if (base.ends_with("_cutout")) {
		base = base.trim_suffix("_cutout");
	}
	static const char *suffixes[] = { "", "_shadow", "_cutout", "_hull" };
	for (const char *suffix : suffixes) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(parent->get_node_or_null(NodePath(base + suffix)));
		if (gi && gi != p_primary && Math::is_equal_approx(gi->get_visibility_range_begin(), p_primary->get_visibility_range_begin())) {
			r_hold.insert(gi);
		}
	}
}

void WorldPartition3D::_actor_terms(Node *p_node, LocalVector<Term> &r_terms, bool &r_unbounded, HashSet<GeometryInstance3D *> &r_hold, AABB &r_aabb, bool &r_has_aabb) const {
	const Transform3D to_local = get_global_transform().affine_inverse();
	if (p_node->has_meta("spatially_loaded") && !bool(p_node->get_meta("spatially_loaded"))) {
		r_unbounded = true; // Unreal's Is Spatially Loaded off
	}
	VisualInstance3D *vi = Object::cast_to<VisualInstance3D>(p_node);
	if (vi) {
		const AABB box = to_local.xform(vi->get_global_transform().xform(vi->get_aabb()));
		if (r_has_aabb) {
			r_aabb.merge_with(box);
		} else {
			r_aabb = box;
			r_has_aabb = true;
		}
	}
	GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(p_node);
	Light3D *light = Object::cast_to<Light3D>(p_node);
	Decal *decal = Object::cast_to<Decal>(p_node);
	AudioStreamPlayer3D *audio = Object::cast_to<AudioStreamPlayer3D>(p_node);
	if (gi) {
		GeometryInstance3D *parent = gi->get_visibility_parent().is_empty() ? nullptr : Object::cast_to<GeometryInstance3D>(gi->get_node_or_null(gi->get_visibility_parent()));
		if (parent && parent->get_visibility_range_begin() > 0.0) {
			// Drawn only while its parent is hidden for being closer than its begin, measured to the parent's box centre.
			Term t;
			t.center = _xz(to_local.xform(parent->get_global_transform().xform(parent->get_aabb()).get_center()));
			t.radius = parent->get_visibility_range_begin() + parent->get_visibility_range_begin_margin();
			r_terms.push_back(t);
			if (_is_hung(gi)) {
				_hold_group(parent, r_hold);
			}
		} else if (gi->get_visibility_range_end() > 0.0) {
			Term t;
			t.center = _xz(to_local.xform(gi->get_global_transform().xform(gi->get_aabb()).get_center()));
			t.radius = gi->get_visibility_range_end() + gi->get_visibility_range_end_margin();
			r_terms.push_back(t);
		} else {
			r_unbounded = true; // drawn at any distance and nothing stands in for it
		}
	} else if (light) {
		if (!Object::cast_to<DirectionalLight3D>(light) && light->is_distance_fade_enabled()) {
			Term t;
			t.center = _xz(to_local.xform(light->get_global_position()));
			t.radius = light->get_distance_fade_begin() + light->get_distance_fade_length();
			r_terms.push_back(t);
		} else {
			r_unbounded = true;
		}
	} else if (decal) {
		if (decal->is_distance_fade_enabled()) {
			Term t;
			t.center = _xz(to_local.xform(decal->get_global_position()));
			t.radius = decal->get_distance_fade_begin() + decal->get_distance_fade_length();
			r_terms.push_back(t);
		} else {
			r_unbounded = true;
		}
	} else if (audio) {
		if (audio->get_max_distance() > 0.0) {
			Term t;
			t.center = _xz(to_local.xform(audio->get_global_position()));
			t.radius = audio->get_max_distance();
			r_terms.push_back(t);
		} else {
			r_unbounded = true;
		}
	} else if (vi && !Object::cast_to<OccluderInstance3D>(vi)) {
		r_unbounded = true; // probes, GI, fog volumes: no range of their own
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_actor_terms(p_node->get_child(i), r_terms, r_unbounded, r_hold, r_aabb, r_has_aabb);
	}
}

// Built-in resources reachable from a value, each with its height (0 for a leaf), so shared ones can be saved leaves
// first and the files that use them link them instead of embedding a copy.
struct WPResourceGraph {
	struct Info {
		int height = 0;
		LocalVector<Resource *> closure; // built-in resources reachable from it, itself included
	};
	HashMap<Resource *, Info> memo;
	HashSet<Resource *> in_progress;
	LocalVector<Ref<Resource>> keep; // holds what memo points at

	static bool is_leaf(const Ref<Resource> &p_res) {
		// Textures and images: one per use (a texture's "image" is a fresh copy each read); scripts are files.
		return Object::cast_to<Texture>(p_res.ptr()) || Object::cast_to<Image>(p_res.ptr()) || Object::cast_to<Script>(p_res.ptr());
	}

	void children(const Variant &p_value, LocalVector<Ref<Resource>> &r_out) {
		switch (p_value.get_type()) {
			case Variant::OBJECT: {
				Ref<Resource> r = p_value;
				if (r.is_valid()) {
					r_out.push_back(r);
				}
			} break;
			case Variant::ARRAY: {
				const Array a = p_value;
				for (int i = 0; i < a.size(); i++) {
					children(a[i], r_out);
				}
			} break;
			case Variant::DICTIONARY: {
				const Dictionary d = p_value;
				for (const KeyValue<Variant, Variant> &kv : d) {
					children(kv.key, r_out);
					children(kv.value, r_out);
				}
			} break;
			default:
				break;
		}
	}

	void resource_children(const Ref<Resource> &p_res, LocalVector<Ref<Resource>> &r_out) {
		Ref<Mesh> mesh = p_res;
		Ref<MultiMesh> mm = p_res;
		if (mesh.is_valid()) {
			// Reading an ArrayMesh's surfaces copies every array: its materials are all it links.
			for (int i = 0; i < mesh->get_surface_count(); i++) {
				if (mesh->surface_get_material(i).is_valid()) {
					r_out.push_back(mesh->surface_get_material(i));
				}
			}
			Ref<ArrayMesh> am = mesh;
			if (am.is_valid() && am->get_shadow_mesh().is_valid()) {
				r_out.push_back(am->get_shadow_mesh());
			}
			return;
		}
		if (mm.is_valid()) {
			if (mm->get_mesh().is_valid()) {
				r_out.push_back(mm->get_mesh());
			}
			return;
		}
		List<PropertyInfo> props;
		p_res->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			if (!(pi.usage & PROPERTY_USAGE_STORAGE) || (pi.type != Variant::OBJECT && pi.type != Variant::ARRAY && pi.type != Variant::DICTIONARY)) {
				continue;
			}
			children(p_res->get(pi.name), r_out);
		}
	}

	Info *visit(const Ref<Resource> &p_res) {
		if (p_res.is_null() || !p_res->is_built_in()) {
			return nullptr; // a file already: linked as it is
		}
		Resource *r = p_res.ptr();
		if (memo.has(r)) {
			return &memo[r];
		}
		if (in_progress.has(r)) {
			return nullptr;
		}
		in_progress.insert(r);
		keep.push_back(p_res);
		Info info;
		info.closure.push_back(r);
		if (!is_leaf(p_res)) {
			LocalVector<Ref<Resource>> kids;
			resource_children(p_res, kids);
			HashSet<Resource *> have;
			have.insert(r);
			for (const Ref<Resource> &k : kids) {
				Info *ki = visit(k);
				if (!ki) {
					continue;
				}
				info.height = MAX(info.height, ki->height + 1);
				for (Resource *c : ki->closure) {
					if (!have.has(c)) {
						have.insert(c);
						info.closure.push_back(c);
					}
				}
			}
		}
		in_progress.erase(r);
		memo.insert(r, info);
		return &memo[r];
	}

	void node_resources(Node *p_node, HashSet<Resource *> &r_set) {
		List<PropertyInfo> props;
		p_node->get_property_list(&props);
		LocalVector<Ref<Resource>> roots;
		for (const PropertyInfo &pi : props) {
			if (!(pi.usage & PROPERTY_USAGE_STORAGE) || (pi.type != Variant::OBJECT && pi.type != Variant::ARRAY && pi.type != Variant::DICTIONARY)) {
				continue;
			}
			children(p_node->get(pi.name), roots);
		}
		for (const Ref<Resource> &r : roots) {
			Info *info = visit(r);
			if (info) {
				for (Resource *c : info->closure) {
					r_set.insert(c);
				}
			}
		}
		for (int i = 0; i < p_node->get_child_count(); i++) {
			Node *c = p_node->get_child(i);
			if (c->get_owner() && c->get_owner() != p_node && !c->get_scene_file_path().is_empty()) {
				continue;
			}
			node_resources(c, r_set);
		}
	}
};

Node3D *WorldPartition3D::_get_holder() {
	if (!holder) {
		holder = memnew(Node3D);
		holder->set_name(CELLS_HOLDER);
		add_child(holder, false, INTERNAL_MODE_BACK);
	}
	return holder;
}

Dictionary WorldPartition3D::partition() {
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), Dictionary(), "WorldPartition3D: partition() needs the node in the tree.");
	ERR_FAIL_COND_V_MSG(cell_path.is_empty(), Dictionary(), "WorldPartition3D: set cell_path first.");
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	WorldProgress progress("world_partition", "World Partition", 6);
	if (is_partitioned()) {
		progress.step("Restoring the actors");
		restore();
	}
	_unload_all_now();
	_clear_runtime();

	progress.step("Baking the stand-ins");
	const Dictionary hlod_stats = bake();
	Node3D *hroot = _get_cells_root();

	progress.step("Measuring the actors");
	struct Actor {
		Node3D *node = nullptr;
		real_t base = 0.0;
		LocalVector<Term> terms;
		HashSet<GeometryInstance3D *> hold;
		String grid;
		real_t size = 0.0;
		Vector2i key;
	};
	LocalVector<Actor> actors;
	int resident = 0;
	const Transform3D to_local = get_global_transform().affine_inverse();
	LocalVector<Node *> children;
	for (int i = 0; i < get_child_count(); i++) {
		Node *c = get_child(i);
		if (c != hroot && c != holder) {
			children.push_back(c);
		}
	}
	for (Node *c : children) {
		Node3D *n3 = Object::cast_to<Node3D>(c);
		if (!n3) {
			resident++;
			continue;
		}
		Actor a;
		a.node = n3;
		bool unbounded = false;
		AABB box;
		bool has_box = false;
		_actor_terms(n3, a.terms, unbounded, a.hold, box, has_box);
		if (unbounded) {
			resident++; // stays in the scene, always loaded
			continue;
		}
		// Nodes that draw nothing (bodies, areas, scripts) are kept within loading_range of the cell.
		Term t;
		t.anywhere = true;
		t.radius = loading_range;
		a.terms.push_back(t);
		for (const Term &term : a.terms) {
			a.base = MAX(a.base, term.radius);
		}
		// Range class: rounded up to 64 m. Its grid's cells are at least a quarter of it; the actor goes on the lowest
		// level whose cells are as wide as it is, by its centre (Unreal's loose hierarchical grid).
		const real_t klass = Math::ceil(a.base / 64.0) * 64.0;
		real_t size = get_cell_size();
		while (size < klass * 0.25) {
			size *= 2.0;
		}
		const real_t base_size = size;
		const Vector3 centre = has_box ? box.get_center() : to_local.xform(n3->get_global_position());
		const real_t extent = has_box ? MAX(box.size.x, box.size.z) : 0.0;
		while (size < extent) {
			size *= 2.0;
		}
		a.grid = vformat("r%d_s%d_l%d", int(klass), int(base_size), int(Math::round(Math::log(size / base_size) / Math::log(2.0))));
		a.size = size;
		a.key = Vector2i(int(Math::floor(centre.x / size)), int(Math::floor(centre.z / size)));
		actors.push_back(std::move(a));
	}

	struct PCell {
		String name;
		String grid;
		real_t size = 0.0;
		Vector2i key;
		LocalVector<uint32_t> actors;
		Node3D *root = nullptr;
		HashSet<Resource *> resources;
	};
	HashMap<String, uint32_t> cell_of;
	LocalVector<PCell> pcells;
	for (uint32_t i = 0; i < actors.size(); i++) {
		const String name = vformat("%s_%d_%d", actors[i].grid, actors[i].key.x, actors[i].key.y).replace("-", "m");
		if (!cell_of.has(name)) {
			PCell pc;
			pc.name = name;
			pc.grid = actors[i].grid;
			pc.size = actors[i].size;
			pc.key = actors[i].key;
			cell_of.insert(name, pcells.size());
			pcells.push_back(pc);
		}
		pcells[cell_of[name]].actors.push_back(i);
	}

	progress.step("Moving the actors into cells");
	Node3D *h = _get_holder();
	Node *scene_owner = get_owner() ? get_owner() : this;
	Array entries;
	for (PCell &pc : pcells) {
		Node3D *root = memnew(Node3D);
		root->set_name(pc.name);
		h->add_child(root);
		pc.root = root;
		const Rect2 rect(Vector2(pc.key) * pc.size, Vector2(pc.size, pc.size));
		real_t reach = 0.0;
		HashSet<GeometryInstance3D *> hold;
		for (uint32_t ai : pc.actors) {
			Actor &a = actors[ai];
			for (const Term &t : a.terms) {
				reach = MAX(reach, t.anywhere ? t.radius : t.radius + _point_rect_distance(t.center, rect));
			}
			for (GeometryInstance3D *g : a.hold) {
				hold.insert(g);
			}
			// Every visibility parent, resolved before the move and set again from the new place.
			LocalVector<Pair<GeometryInstance3D *, Node *>> parents;
			LocalVector<Node *> stack;
			stack.push_back(a.node);
			while (!stack.is_empty()) {
				Node *n = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				GeometryInstance3D *g = Object::cast_to<GeometryInstance3D>(n);
				if (g && !g->get_visibility_parent().is_empty()) {
					Node *target = g->get_node_or_null(g->get_visibility_parent());
					if (target) {
						parents.push_back(Pair<GeometryInstance3D *, Node *>(g, target));
						g->set_visibility_parent(NodePath()); // set again after the move
					}
				}
				for (int i = 0; i < n->get_child_count(); i++) {
					stack.push_back(n->get_child(i));
				}
			}
			remove_child(a.node);
			root->add_child(a.node);
			for (const Pair<GeometryInstance3D *, Node *> &p : parents) {
				p.first->set_visibility_parent(p.first->get_path_to(p.second));
			}
			// Owned by the cell, so the cell's scene holds it; nodes of a scene instanced inside keep their owner.
			stack.push_back(a.node);
			while (!stack.is_empty()) {
				Node *n = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				Node *o = n->get_owner();
				if (!o || !root->is_ancestor_of(o)) {
					n->set_owner(root);
				}
				for (int i = 0; i < n->get_child_count(); i++) {
					stack.push_back(n->get_child(i));
				}
			}
		}
		Dictionary e;
		e["file"] = cell_path.path_join(pc.name + ".res");
		e["rect"] = rect;
		e["reach"] = reach;
		e["grid"] = pc.grid;
		e["size"] = pc.size;
		e["actors"] = (int)pc.actors.size();
		// Stand-ins by their index under the HLOD root: resolved in O(1) at run time.
		PackedInt32Array held_index;
		for (GeometryInstance3D *g : hold) {
			if (g->get_parent() == hroot) {
				held_index.push_back(g->get_index());
			}
		}
		held_index.sort();
		e["hold"] = held_index;
		entries.push_back(e);
	}

	progress.step("Saving the cells");
	Ref<DirAccess> da = DirAccess::create_for_path(cell_path);
	da->make_dir_recursive(cell_path);
	da->make_dir_recursive(cell_path.path_join("shared"));
	// Files a previous partition left.
	for (const String &f : DirAccess::get_files_at(cell_path)) {
		if (f.get_extension() == "scn" || f.get_extension() == "res") {
			da->remove(cell_path.path_join(f));
		}
	}
	for (const String &f : DirAccess::get_files_at(cell_path.path_join("shared"))) {
		if (f.get_extension() == "res") {
			da->remove(cell_path.path_join("shared").path_join(f));
		}
	}
	// Built-in resources used by more than one cell are saved once and linked (Decima: every file once, counted).
	WPResourceGraph graph;
	HashMap<Resource *, int> used_by;
	for (PCell &pc : pcells) {
		graph.node_resources(pc.root, pc.resources);
		for (Resource *r : pc.resources) {
			used_by[r] = (used_by.has(r) ? used_by[r] : 0) + 1;
		}
	}
	LocalVector<Pair<int, Resource *>> shared;
	for (const KeyValue<Resource *, int> &kv : used_by) {
		if (kv.value > 1) {
			shared.push_back(Pair<int, Resource *>(graph.memo[kv.key].height, kv.key));
		}
	}
	struct ByHeight {
		_FORCE_INLINE_ bool operator()(const Pair<int, Resource *> &a, const Pair<int, Resource *> &b) const {
			if (a.first != b.first) {
				return a.first < b.first;
			}
			return a.second->get_instance_id() < b.second->get_instance_id();
		}
	};
	shared.sort_custom<ByHeight>();
	int shared_saved = 0;
	for (uint32_t i = 0; i < shared.size(); i++) {
		Ref<Resource> r(shared[i].second);
		const String file = cell_path.path_join("shared").path_join(vformat("%d_%s.res", i, r->get_class()));
		if (ResourceSaver::save(r, file) == OK) {
			r->set_path(file, true);
			shared_saved++;
		}
	}
	int saved = 0;
	int data_actors = 0;
	int data_instances = 0;
	int data_bodies = 0;
	Dictionary kept_as_nodes; // why actors stayed nodes, with counts
	for (uint32_t i = 0; i < pcells.size(); i++) {
		PCell &pc = pcells[i];
		if (i % 64 == 0) {
			progress.step(vformat("Saving the cells (%d of %d)", i, pcells.size()), 4);
		}
		Dictionary e = entries[i];
		// Static meshes and bodies become data (Unreal's FastGeo): no node at run time. The actors themselves are kept
		// in restore_scene for restore().
		Ref<WorldCell> wc;
		wc.instantiate();
		Node3D *rroot = memnew(Node3D);
		rroot->set_name(pc.name + "_data");
		h->add_child(rroot);
		if (fast_geometry) {
			WorldCell::Builder builder;
			LocalVector<Node3D *> movers;
			for (int k = 0; k < pc.root->get_child_count(); k++) {
				Node3D *a = Object::cast_to<Node3D>(pc.root->get_child(k));
				String why;
				if (a && WorldCell::is_data_actor(a, hroot, &why)) {
					movers.push_back(a);
				} else if (!why.is_empty()) {
					const String reason = why.get_slicec(' ', 1) + " " + why.get_slicec(' ', 2) + " " + why.get_slicec(' ', 3);
					kept_as_nodes[reason] = int(kept_as_nodes.get(reason, 0)) + 1;
				}
			}
			for (Node3D *a : movers) {
				wc->add_actor(a, to_local, hroot, builder);
				pc.root->remove_child(a);
				rroot->add_child(a);
				LocalVector<Node *> stack;
				stack.push_back(a);
				while (!stack.is_empty()) {
					Node *n = stack[stack.size() - 1];
					stack.resize(stack.size() - 1);
					if (n->get_owner() == pc.root) {
						n->set_owner(rroot);
					}
					for (int c = 0; c < n->get_child_count(); c++) {
						stack.push_back(n->get_child(c));
					}
				}
			}
			data_actors += movers.size();
		}
		bool ok = true;
		if (pc.root->get_child_count() > 0) {
			Ref<PackedScene> ps;
			ps.instantiate();
			ok = ok && ps->pack(pc.root) == OK;
			wc->nodes = ps;
		}
		if (rroot->get_child_count() > 0) {
			Ref<PackedScene> ps;
			ps.instantiate();
			ok = ok && ps->pack(rroot) == OK;
			wc->restore_scene = ps;
		}
		e["instances"] = wc->get_instance_count();
		e["bodies"] = wc->get_body_count();
		data_instances += wc->get_instance_count();
		data_bodies += wc->get_body_count();
		if (ok && ResourceSaver::save(wc, e["file"], ResourceSaver::FLAG_COMPRESS) == OK) {
			saved++;
		} else {
			ERR_PRINT(vformat("WorldPartition3D: could not save cell %s.", e["file"]));
		}
		h->remove_child(pc.root);
		memdelete(pc.root);
		pc.root = nullptr;
		h->remove_child(rroot);
		memdelete(rroot);
	}
	// Stand-in cells (Unreal's spatially loaded HLOD layers, a runtime grid per layer): every stand-in hung on a coarser
	// one draws only inside that parent's switch distance, so it is loaded only there, one cell per parent; the top
	// level, hung on nothing, stays in. Out, a node keeps an empty mesh with its own box, so every switch distance and
	// visibility dependency is unchanged; a needed cell not in yet holds its parent.
	int stand_in_cells = 0;
	int stand_in_nodes = 0;
	if (stream_stand_ins && hroot) {
		progress.step("Saving the stand-in cells");
		struct SCell {
			GeometryInstance3D *parent = nullptr;
			int level = 0;
			LocalVector<int> nodes;
		};
		HashMap<GeometryInstance3D *, uint32_t> scell_of;
		LocalVector<SCell> scells;
		for (int k = 0; k < hroot->get_child_count(); k++) {
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(hroot->get_child(k));
			if (!mi || mi->get_mesh().is_null() || mi->get_visibility_parent().is_empty()) {
				continue;
			}
			GeometryInstance3D *parent = Object::cast_to<GeometryInstance3D>(mi->get_node_or_null(mi->get_visibility_parent()));
			if (!parent || parent->get_parent() != hroot || parent->get_visibility_range_begin() <= 0.0) {
				continue;
			}
			// The parent's level from its name ("L<level>_<x>_<z>..."): its cells are the grid of this one.
			const String pn = parent->get_name();
			if (!pn.begins_with("L")) {
				continue;
			}
			if (!scell_of.has(parent)) {
				SCell sc;
				sc.parent = parent;
				sc.level = pn.get_slicec('_', 0).substr(1).to_int();
				scell_of.insert(parent, scells.size());
				scells.push_back(sc);
			}
			scells[scell_of[parent]].nodes.push_back(k);
		}
		if (stand_in_out.is_null()) {
			stand_in_out.instantiate();
		}
		for (uint32_t i = 0; i < scells.size(); i++) {
			SCell &sc = scells[i];
			const real_t size = get_cell_size() * Math::pow(2.0, (double)sc.level);
			const Vector2 pc = _xz(to_local.xform(sc.parent->get_global_transform().xform(sc.parent->get_aabb()).get_center()));
			const Vector2i key(int(Math::floor(pc.x / size)), int(Math::floor(pc.y / size)));
			const Rect2 rect(Vector2(key) * size, Vector2(size, size));
			// Drawn only while a view is inside the parent's switch distance; held (as an actor's stand-in) only inside
			// its own. The reach covers both, measured to the cell.
			real_t reach = sc.parent->get_visibility_range_begin() + sc.parent->get_visibility_range_begin_margin() + _point_rect_distance(pc, rect);
			Ref<WorldCell> wc;
			wc.instantiate();
			for (int k : sc.nodes) {
				MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(hroot->get_child(k));
				const Vector2 c = _xz(to_local.xform(mi->get_global_transform().xform(mi->get_aabb()).get_center()));
				if (mi->get_visibility_range_begin() > 0.0) {
					reach = MAX(reach, mi->get_visibility_range_begin() + mi->get_visibility_range_begin_margin() + _point_rect_distance(c, rect));
				}
				wc->stand_in_nodes.push_back(k);
				wc->stand_in_meshes.push_back(mi->get_mesh());
			}
			const String name = vformat("standins_l%d_%d_%d_%d", sc.level, key.x, key.y, sc.parent->get_index()).replace("-", "m");
			Dictionary e;
			e["file"] = cell_path.path_join(name + ".res");
			e["rect"] = rect;
			e["reach"] = reach;
			e["grid"] = vformat("standins_l%d", sc.level);
			e["size"] = size;
			e["actors"] = 0;
			e["stand_ins"] = (int)sc.nodes.size();
			PackedInt32Array held_index;
			held_index.push_back(sc.parent->get_index());
			e["hold"] = held_index;
			if (ResourceSaver::save(wc, e["file"], ResourceSaver::FLAG_COMPRESS) != OK) {
				ERR_PRINT(vformat("WorldPartition3D: could not save stand-in cell %s.", e["file"]));
				continue; // its stand-ins stay in
			}
			for (int k : sc.nodes) {
				Object::cast_to<MeshInstance3D>(hroot->get_child(k))->set_mesh(stand_in_out);
			}
			entries.push_back(e);
			stand_in_cells++;
			stand_in_nodes += sc.nodes.size();
		}
	}
	// Occluder cells: the baked occluders loaded only within occluder_distance of a view. Godot's occlusion buffer
	// has about one ray per pixel of a small buffer (occlusion_rays_per_thread x threads), so an occluder much
	// farther than its size times the buffer's rows per radian covers no ray and culls nothing; leaving it out
	// can only draw more, never less.
	int occluder_cells = 0;
	if (occluder_distance > 0.0 && hroot) {
		const real_t size = MAX(get_cell_size() * 8.0, occluder_distance * 0.5);
		HashMap<Vector2i, Ref<WorldCell>> ocells;
		for (int k = 0; k < hroot->get_child_count(); k++) {
			OccluderInstance3D *oi = Object::cast_to<OccluderInstance3D>(hroot->get_child(k));
			if (!oi || oi->get_occluder().is_null()) {
				continue;
			}
			const Vector2 c = _xz(to_local.xform(oi->get_global_position()));
			const Vector2i key(int(Math::floor(c.x / size)), int(Math::floor(c.y / size)));
			if (!ocells.has(key)) {
				Ref<WorldCell> wc;
				wc.instantiate();
				ocells.insert(key, wc);
			}
			ocells[key]->stand_in_nodes.push_back(k);
			ocells[key]->stand_in_meshes.push_back(oi->get_occluder());
		}
		for (const KeyValue<Vector2i, Ref<WorldCell>> &kv : ocells) {
			const String name = vformat("occluders_%d_%d", kv.key.x, kv.key.y).replace("-", "m");
			Dictionary e;
			e["file"] = cell_path.path_join(name + ".res");
			e["rect"] = Rect2(Vector2(kv.key) * size, Vector2(size, size));
			e["reach"] = occluder_distance;
			e["grid"] = "occluders";
			e["size"] = size;
			e["actors"] = 0;
			e["stand_ins"] = kv.value->stand_in_nodes.size();
			e["hold"] = PackedInt32Array();
			if (ResourceSaver::save(kv.value, e["file"], ResourceSaver::FLAG_COMPRESS) != OK) {
				ERR_PRINT(vformat("WorldPartition3D: could not save occluder cell %s.", e["file"]));
				continue; // its occluders stay in
			}
			for (int k : kv.value->stand_in_nodes) {
				Object::cast_to<OccluderInstance3D>(hroot->get_child(k))->set_occluder(Ref<Occluder3D>());
			}
			entries.push_back(e);
			occluder_cells++;
		}
	}
	(void)scene_owner;
	cells_data = entries;
	_build_runtime();
	notify_property_list_changed();

	Dictionary st;
	st["hlod"] = hlod_stats;
	st["actors"] = (int)actors.size();
	st["resident_actors"] = resident;
	st["cells"] = (int)pcells.size();
	st["cells_saved"] = saved;
	st["shared_resources"] = shared_saved;
	st["data_actors"] = data_actors;
	st["data_instances"] = data_instances;
	st["data_bodies"] = data_bodies;
	st["kept_as_nodes"] = kept_as_nodes;
	st["stand_in_cells"] = stand_in_cells;
	st["stand_in_nodes"] = stand_in_nodes;
	st["occluder_cells"] = occluder_cells;
	st["grids"] = (int)grids.size();
	st["msec"] = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	return st;
}

void WorldPartition3D::_restore_scene(const Ref<PackedScene> &p_scene, Node3D *p_holder, Node *p_owner, int &r_restored) {
	if (p_scene.is_null()) {
		return;
	}
	Node *root = p_scene->instantiate();
	if (!root) {
		return;
	}
	p_holder->add_child(root);
	LocalVector<Node *> kids;
	for (int k = 0; k < root->get_child_count(); k++) {
		kids.push_back(root->get_child(k));
	}
	for (Node *a : kids) {
		LocalVector<Pair<GeometryInstance3D *, Node *>> parents;
		LocalVector<Node *> stack;
		stack.push_back(a);
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			GeometryInstance3D *g = Object::cast_to<GeometryInstance3D>(n);
			if (g && !g->get_visibility_parent().is_empty()) {
				Node *target = g->get_node_or_null(g->get_visibility_parent());
				if (target) {
					parents.push_back(Pair<GeometryInstance3D *, Node *>(g, target));
					g->set_visibility_parent(NodePath()); // set again after the move
				}
			}
			for (int c = 0; c < n->get_child_count(); c++) {
				stack.push_back(n->get_child(c));
			}
		}
		root->remove_child(a);
		add_child(a);
		for (const Pair<GeometryInstance3D *, Node *> &p : parents) {
			p.first->set_visibility_parent(p.first->get_path_to(p.second));
		}
		stack.push_back(a);
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (!n->get_owner() || !a->is_ancestor_of(n->get_owner())) {
				n->set_owner(p_owner); // the scene's owner in the editor, none in a game
			}
			for (int c = 0; c < n->get_child_count(); c++) {
				stack.push_back(n->get_child(c));
			}
		}
		r_restored++;
	}
	p_holder->remove_child(root);
	memdelete(root);
}

Dictionary WorldPartition3D::restore() {
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), Dictionary(), "WorldPartition3D: restore() needs the node in the tree.");
	_unload_all_now();
	Node3D *h = _get_holder();
	Node *owner = get_owner() ? get_owner() : (Engine::get_singleton()->is_editor_hint() ? this : nullptr);
	int restored = 0;
	WorldProgress progress("world_partition_restore", "World Partition", MAX(1, cells_data.size() / 64));
	for (int i = 0; i < cells_data.size(); i++) {
		if (i % 64 == 0) {
			progress.step(vformat("Restoring the actors (%d of %d cells)", i, cells_data.size()));
		}
		const Dictionary e = cells_data[i];
		Ref<Resource> res = ResourceLoader::load(e["file"]);
		Ref<WorldCell> wc = res;
		if (wc.is_valid()) {
			_restore_scene(wc->nodes, h, owner, restored);
			_restore_scene(wc->restore_scene, h, owner, restored);
			// A stand-in cell: its meshes back on their nodes, which stay in the scene again.
			Node *hroot = _get_cells_root();
			for (int k = 0; hroot && k < wc->stand_in_nodes.size(); k++) {
				Node *n = wc->stand_in_nodes[k] < hroot->get_child_count() ? hroot->get_child(wc->stand_in_nodes[k]) : nullptr;
				if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n)) {
					mi->set_mesh(wc->stand_in_meshes[k]);
				} else if (OccluderInstance3D *oi = Object::cast_to<OccluderInstance3D>(n)) {
					oi->set_occluder(wc->stand_in_meshes[k]);
				}
			}
		} else if (Ref<PackedScene>(res).is_valid()) {
			_restore_scene(res, h, owner, restored); // a partition from before data cells
		} else {
			ERR_PRINT(vformat("WorldPartition3D: missing cell %s.", e["file"]));
		}
	}
	cells_data.clear();
	_clear_runtime();
	notify_property_list_changed();
	Dictionary st;
	st["actors"] = restored;
	return st;
}

// ---------------------------------------------------------------------------------------------------------------
// Run time.

void WorldPartition3D::set_cells_data(const Array &p_cells) {
	_unload_all_now();
	_clear_runtime();
	cells_data = p_cells;
}

void WorldPartition3D::set_streaming(bool p_enable) {
	if (streaming == p_enable) {
		return;
	}
	streaming = p_enable;
	if (is_inside_tree() && built) {
		if (streaming) {
			_unload_all_now();
		} else {
			_load_all_now();
		}
	}
}

void WorldPartition3D::_clear_runtime() {
	cells.clear();
	holds.clear();
	holds_prewarmed = 0;
	grids.clear();
	active_cells.clear();
	built = false;
}

void WorldPartition3D::_build_runtime() {
	_clear_runtime();
	HashMap<String, int> grid_of;
	HashMap<int32_t, uint32_t> hold_of;
	cells.resize(cells_data.size());
	for (int i = 0; i < cells_data.size(); i++) {
		const Dictionary e = cells_data[i];
		Cell &c = cells[i];
		c.file = e.get("file", String());
		c.rect = e.get("rect", Rect2());
		c.reach = e.get("reach", 0.0);
		static SafeNumeric<int64_t> next_rt_cell;
		c.rt_cell = int64_t(next_rt_cell.increment()); // one id per cell for the process (renderer cell ids must be unique)
		const PackedInt32Array hi = e.get("hold", PackedInt32Array());
		for (int32_t child : hi) {
			if (!hold_of.has(child)) {
				hold_of.insert(child, holds.size());
				HoldNode h;
				h.child = child;
				holds.push_back(h);
			}
			c.hold.push_back(hold_of[child]);
		}
		c.actor_count = e.get("actors", 0);
		c.stand_in = int(e.get("stand_ins", 0)) > 0;
		const String g = e.get("grid", String());
		if (!grid_of.has(g)) {
			grid_of.insert(g, grids.size());
			Grid gr;
			gr.size = e.get("size", c.rect.size.x);
			grids.push_back(gr);
		}
		c.grid = grid_of[g];
		Grid &gr = grids[c.grid];
		gr.reach_max = MAX(gr.reach_max, c.reach);
		gr.reach_min = gr.reach_min > 0.0 ? MIN(gr.reach_min, c.reach) : c.reach;
		const Vector2i key(int(Math::floor((c.rect.position.x + gr.size * 0.5) / gr.size)), int(Math::floor((c.rect.position.y + gr.size * 0.5) / gr.size)));
		if (gr.cells.has(key)) {
			gr.overflow.push_back(i); // a second cell on one key (a stand-in cell of a rotated partition): always checked
		} else {
			gr.cells.insert(key, i);
		}
	}
	for (Grid &gr : grids) {
		// Half the hysteresis of its nearest cell: a cell found with this padding is still kept when it is dropped.
		gr.slack = unload_hysteresis * 0.5 * gr.reach_min;
	}
	built = true;
}

Camera3D *WorldPartition3D::_view_camera() const {
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		EditorInterface *ei = EditorInterface::get_singleton();
		SubViewport *vp = ei ? ei->get_editor_viewport_3d(0) : nullptr;
		return vp ? vp->get_camera_3d() : nullptr;
	}
#endif
	Viewport *vp = get_viewport();
	return vp ? vp->get_camera_3d() : nullptr;
}

void WorldPartition3D::_load_task(void *p_job) {
	// Instantiation only: the file is read by ResourceLoader's threaded load, claimed on the main thread. A plain
	// ResourceLoader::load here would wait for the main thread to connect the loaded resources' changed signals,
	// a deadlock whenever the main thread waits for this task (flush, a loading screen).
	LoadJob *job = static_cast<LoadJob *>(p_job);
	Ref<PackedScene> ps = job->scene;
	job->scene.unref();
	// Data geometry: render instances made here (RenderingServer queues calls from workers), no nodes.
	if (job->geo.is_valid()) {
		job->geo->create_instances(job->spawn, job->instances);
		job->geo->create_bodies(0, job->geo->get_body_count(), RID(), job->spawn.xform, job->spawn.owner, job->bodies);
	}
	Node *root = ps.is_valid() ? ps->instantiate() : memnew(Node3D);
	if (!root) {
		return;
	}
	// Detached here, out of any tree, so the main thread adds them one by one.
	while (root->get_child_count() > 0) {
		Node *c = root->get_child(0);
		root->remove_child(c);
		// Owned by the cell's root in the file; in the tree they belong to nothing (as nodes added by a script).
		LocalVector<Node *> stack;
		stack.push_back(c);
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (n->get_owner() == root || !n->get_owner()) {
				n->set_owner(nullptr);
			}
			for (int i = 0; i < n->get_child_count(); i++) {
				stack.push_back(n->get_child(i));
			}
		}
		job->actors.push_back(c);
	}
	job->root = root;
}

void WorldPartition3D::_start_load(uint32_t p_cell) {
	Cell &c = cells[p_cell];
	c.job = memnew(LoadJob);
	c.job->file = c.file;
	// Read by ResourceLoader on a low-priority worker (frame jobs come first: Decima's split), then instantiated
	// on another (_advance_load).
	if (ResourceLoader::load_threaded_request(c.file) == OK) {
		c.job->requested = true;
	}
	_prepare_spawn(c, c.job->spawn);
	c.state = CELL_LOADING;
	if (!c.active) {
		c.active = true;
		active_cells.push_back(p_cell);
	}
}

void WorldPartition3D::_free_job(LoadJob *p_job) {
	if (!p_job) {
		return;
	}
	if (p_job->requested) {
		abandoned.push_back(p_job->file); // its request must still be claimed
		p_job->requested = false;
	}
	if (p_job->task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_job->task); // instantiation: never waits on us
		p_job->task = WorkerThreadPool::INVALID_TASK_ID;
	}
	if (p_job->root) {
		p_job->actors.push_back(p_job->root);
		p_job->root = nullptr;
	}
	_free_detached(p_job->actors);
	for (const RID &r : p_job->instances) {
		RenderingServer::get_singleton()->free_rid(r); // made on the worker, never counted
	}
	for (const RID &r : p_job->bodies) {
		PhysicsServer3D::get_singleton()->free_rid(r);
	}
	memdelete(p_job);
}

void WorldPartition3D::_claim_abandoned(bool p_block) {
	for (int64_t i = int64_t(abandoned.size()) - 1; i >= 0; i--) {
		if (p_block || ResourceLoader::load_threaded_get_status(abandoned[i]) != ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
			ResourceLoader::load_threaded_get(abandoned[i]); // releases the request; the scene goes with it
			abandoned.remove_at_unordered(i);
		}
	}
}

bool WorldPartition3D::_advance_load(Cell &r_cell, bool p_block) {
	// Main thread only. Returns true once the cell has left CELL_LOADING.
	LoadJob *job = r_cell.job;
	if (job->requested) {
		if (!p_block && ResourceLoader::load_threaded_get_status(job->file) == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
			return false;
		}
		job->requested = false;
		const Ref<Resource> res = ResourceLoader::load_threaded_get(job->file); // on the main thread: connections made here
		job->geo = res;
		job->scene = job->geo.is_valid() ? job->geo->nodes : Ref<PackedScene>(res); // .scn: a partition from before data cells
		if (job->geo.is_valid() || job->scene.is_valid()) {
			if (p_block) {
				_load_task(job);
			} else {
				job->task = WorkerThreadPool::get_singleton()->add_native_task(&WorldPartition3D::_load_task, job, false, "WorldPartition3D cell");
				return false;
			}
		}
	} else if (job->task != WorkerThreadPool::INVALID_TASK_ID) {
		if (!p_block && !WorkerThreadPool::get_singleton()->is_task_completed(job->task)) {
			return false;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		job->task = WorkerThreadPool::INVALID_TASK_ID;
	}
	if (!job->root) {
		ERR_PRINT(vformat("WorldPartition3D: could not load cell %s.", r_cell.file));
		_free_job(job);
		r_cell.job = nullptr;
		r_cell.state = CELL_UNLOADED;
		return true;
	}
	r_cell.state = CELL_READY;
	return true;
}

bool WorldPartition3D::_step_add(Cell &r_cell) {
	if (r_cell.state == CELL_READY) {
		r_cell.root = Object::cast_to<Node3D>(r_cell.job->root);
		if (!r_cell.root) {
			_free_job(r_cell.job);
			r_cell.job = nullptr;
			r_cell.state = CELL_UNLOADED;
			return true;
		}
		r_cell.pending = r_cell.job->actors;
		r_cell.job->actors.clear();
		r_cell.job->root = nullptr;
		r_cell.geo = r_cell.job->geo;
		r_cell.instances = r_cell.job->instances;
		r_cell.job->instances.clear();
		fast_instances += r_cell.instances.size();
		r_cell.bodies = r_cell.job->bodies;
		r_cell.job->bodies.clear();
		fast_bodies += r_cell.bodies.size();
		r_cell.bodies_in = 0;
		memdelete(r_cell.job);
		r_cell.job = nullptr;
		r_cell.pending.reverse(); // popped from the back, in saved order
		_get_holder()->add_child(r_cell.root);
		r_cell.state = CELL_ADDING;
		return true;
	}
	// Data bodies join the physics space here, a slice a step (as a CollisionObject3D does on entering the tree).
	if (r_cell.bodies_in < r_cell.bodies.size()) {
		const RID space = get_world_3d()->get_space();
		const uint32_t to = MIN(r_cell.bodies_in + 32, r_cell.bodies.size());
		for (uint32_t b = r_cell.bodies_in; b < to; b++) {
			PhysicsServer3D::get_singleton()->body_set_space(r_cell.bodies[b], space);
		}
		r_cell.bodies_in = to;
		if (r_cell.pending.is_empty() && r_cell.bodies_in == r_cell.bodies.size() && r_cell.geo->stand_in_nodes.is_empty()) {
			r_cell.state = CELL_LOADED;
			loads++;
		}
		return true;
	}
	// Stand-in meshes onto their nodes, a slice a step.
	if (r_cell.geo.is_valid() && r_cell.stand_ins_in < uint32_t(r_cell.geo->stand_in_nodes.size())) {
		_swap_stand_ins(r_cell, MIN(r_cell.stand_ins_in + 16, uint32_t(r_cell.geo->stand_in_nodes.size())));
		if (r_cell.pending.is_empty() && r_cell.stand_ins_in == uint32_t(r_cell.geo->stand_in_nodes.size())) {
			r_cell.state = CELL_LOADED;
			loads++;
		}
		return true;
	}
	if (r_cell.pending.is_empty()) {
		r_cell.state = CELL_LOADED;
		loads++;
		return true;
	}
	Node *a = r_cell.pending[r_cell.pending.size() - 1];
	r_cell.pending.resize(r_cell.pending.size() - 1);
	r_cell.root->add_child(a);
	if (path_tracing_cells) {
		_tag_rt_cell(a, r_cell.rt_cell);
	}
	actors_resident++;
	if (r_cell.pending.is_empty()) {
		r_cell.state = CELL_LOADED;
		loads++;
	}
	return true;
}

bool WorldPartition3D::_step_remove(Cell &r_cell) {
	if (r_cell.stand_ins_in > 0) {
		_swap_stand_ins(r_cell, r_cell.stand_ins_in > 16 ? r_cell.stand_ins_in - 16 : 0);
		return true;
	}
	if (!r_cell.bodies.is_empty() || !r_cell.instances.is_empty()) {
		_free_rids(r_cell.instances, r_cell.bodies, 8); // small slices: freeing runs the server work here
		return true;
	}
	if (r_cell.root && r_cell.root->get_child_count() > 0) {
		Node *a = r_cell.root->get_child(r_cell.root->get_child_count() - 1);
		r_cell.root->remove_child(a);
		memdelete(a);
		actors_resident--;
		return true;
	}
	if (r_cell.root) {
		_get_holder()->remove_child(r_cell.root);
		memdelete(r_cell.root);
		r_cell.root = nullptr;
	}
	r_cell.geo.unref();
	r_cell.state = CELL_UNLOADED;
	unloads++;
	return true;
}

void WorldPartition3D::_swap_stand_ins(Cell &r_cell, uint32_t p_to) {
	// Main thread. A stand-in node only changes what it draws: its box, switch distances and children stay.
	Node *hroot = _get_cells_root();
	if (!hroot || r_cell.geo.is_null()) {
		return;
	}
	const PackedInt32Array &nodes = r_cell.geo->stand_in_nodes;
	if (stand_in_out.is_null()) {
		stand_in_out.instantiate();
	}
	// A stand-in mesh, or an occluder (occluder cells): out, a mesh node draws nothing and an occluder node has none.
	auto put = [&](uint32_t i, bool p_in) {
		Node *n = nodes[i] < hroot->get_child_count() ? hroot->get_child(nodes[i]) : nullptr;
		if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n)) {
			mi->set_mesh(p_in ? Ref<Mesh>(r_cell.geo->stand_in_meshes[i]) : Ref<Mesh>(stand_in_out));
		} else if (OccluderInstance3D *oi = Object::cast_to<OccluderInstance3D>(n)) {
			oi->set_occluder(p_in ? Ref<Occluder3D>(r_cell.geo->stand_in_meshes[i]) : Ref<Occluder3D>());
		}
	};
	while (r_cell.stand_ins_in < p_to) {
		put(r_cell.stand_ins_in++, true);
		stand_ins_resident++;
	}
	while (r_cell.stand_ins_in > p_to) {
		put(--r_cell.stand_ins_in, false);
		stand_ins_resident--;
	}
}

void WorldPartition3D::_prepare_spawn(const Cell &p_cell, WorldCell::Spawn &r_spawn) {
	// Main thread, when a load starts: what the worker needs to make the cell's render instances.
	r_spawn.scenario = get_world_3d().is_valid() ? get_world_3d()->get_scenario() : RID();
	r_spawn.xform = get_global_transform();
	r_spawn.owner = get_instance_id();
	r_spawn.visible = is_visible_in_tree();
	r_spawn.rt_cell = p_cell.rt_cell;
	r_spawn.rt_hooks = path_tracing_cells;
	r_spawn.parents.clear();
	Node *hroot = _get_cells_root();
	if (hroot) {
		for (uint32_t hi : p_cell.hold) {
			const int child = holds[hi].child;
			GeometryInstance3D *gi = (child >= 0 && child < hroot->get_child_count()) ? Object::cast_to<GeometryInstance3D>(hroot->get_child(child)) : nullptr;
			if (gi) {
				r_spawn.parents.insert(child, gi->get_instance());
			}
		}
	}
}

void WorldPartition3D::_free_rids(LocalVector<RID> &r_instances, LocalVector<RID> &r_bodies, int p_max) {
	// Bodies first (they leave the physics world), then instances; at most p_max (0: all), from the back.
	int n = 0;
	while (!r_bodies.is_empty() && (p_max == 0 || n < p_max)) {
		PhysicsServer3D::get_singleton()->free_rid(r_bodies[r_bodies.size() - 1]);
		r_bodies.resize(r_bodies.size() - 1);
		fast_bodies--;
		n += 4;
	}
	while (!r_instances.is_empty() && (p_max == 0 || n < p_max)) {
		RenderingServer::get_singleton()->free_rid(r_instances[r_instances.size() - 1]);
		r_instances.resize(r_instances.size() - 1);
		fast_instances--;
		n++;
	}
}

void WorldPartition3D::_update_fast_transforms() {
	const Transform3D xf = get_global_transform();
	for (uint32_t idx : active_cells) {
		Cell &c = cells[idx];
		if (c.geo.is_null()) {
			continue;
		}
		for (uint32_t i = 0; i < c.instances.size(); i++) {
			RenderingServer::get_singleton()->instance_set_transform(c.instances[i], xf * Transform3D(c.geo->inst_xforms[i]));
		}
		for (uint32_t b = 0; b < c.bodies.size(); b++) {
			PhysicsServer3D::get_singleton()->body_set_state(c.bodies[b], PhysicsServer3D::BODY_STATE_TRANSFORM, xf * Transform3D(c.geo->body_xforms[b]));
		}
	}
}

void WorldPartition3D::_update_fast_visibility() {
	const bool vis = is_visible_in_tree();
	for (uint32_t idx : active_cells) {
		for (const RID &r : cells[idx].instances) {
			RenderingServer::get_singleton()->instance_set_visible(r, vis);
		}
	}
}

String WorldPartition3D::get_body_actor(RID p_body) const {
	for (uint32_t idx : active_cells) {
		const Cell &c = cells[idx];
		for (uint32_t b = 0; b < c.bodies.size(); b++) {
			if (c.bodies[b] == p_body) {
				return c.geo->body_actors[b];
			}
		}
	}
	return String();
}

WorldPartition3D::HoldNode *WorldPartition3D::_resolve_hold(uint32_t p_hold) {
	HoldNode &h = holds[p_hold];
	if (!h.resolved) {
		h.resolved = true;
		Node *hroot = get_node_or_null(NodePath("HLODCells"));
		GeometryInstance3D *gi = (hroot && h.child >= 0 && h.child < hroot->get_child_count()) ? Object::cast_to<GeometryInstance3D>(hroot->get_child(h.child)) : nullptr;
		if (gi) {
			h.id = gi->get_instance_id();
			const Vector2 *own = held.getptr(h.id);
			const real_t begin = own ? own->x : gi->get_visibility_range_begin();
			const real_t margin = own ? own->y : gi->get_visibility_range_begin_margin();
			h.reach = begin + margin;
			h.center = get_global_transform().affine_inverse().xform(gi->get_global_transform().xform(gi->get_aabb()).get_center());
		}
	}
	return h.id.is_valid() ? &h : nullptr;
}

void WorldPartition3D::_free_nodes_task(void *p_nodes) {
	LocalVector<Node *> *nodes = static_cast<LocalVector<Node *> *>(p_nodes);
	for (Node *n : *nodes) {
		memdelete(n);
	}
	memdelete(nodes);
}

void WorldPartition3D::_free_detached(LocalVector<Node *> &r_nodes) {
	// Never in the tree, so any thread may free them (Godot: nodes outside the tree are not bound to the main thread).
	if (r_nodes.is_empty()) {
		return;
	}
	if (free_now) {
		for (Node *n : r_nodes) {
			memdelete(n);
		}
		r_nodes.clear();
		return;
	}
	LocalVector<Node *> *nodes = memnew(LocalVector<Node *>);
	*nodes = r_nodes;
	r_nodes.clear();
	WorkerThreadPool::get_singleton()->add_native_task(&WorldPartition3D::_free_nodes_task, nodes, false, "WorldPartition3D free");
}

void WorldPartition3D::_set_holds(const HashSet<ObjectID> &p_hold) {
	LocalVector<ObjectID> release;
	for (const KeyValue<ObjectID, Vector2> &kv : held) {
		if (!p_hold.has(kv.key)) {
			release.push_back(kv.key);
		}
	}
	for (const ObjectID &id : release) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(ObjectDB::get_instance(id));
		if (gi) {
			gi->set_visibility_range_begin(held[id].x);
			gi->set_visibility_range_begin_margin(held[id].y);
		}
		held.erase(id);
	}
	for (const ObjectID &id : p_hold) {
		if (held.has(id)) {
			continue;
		}
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(ObjectDB::get_instance(id));
		if (!gi) {
			continue;
		}
		held.insert(id, Vector2(gi->get_visibility_range_begin(), gi->get_visibility_range_begin_margin()));
		gi->set_visibility_range_begin(HELD_BEGIN);
		gi->set_visibility_range_begin_margin(0.0);
	}
}

void WorldPartition3D::_tag_rt_cell(Node *p_actor, int64_t p_cell) {
	// The path tracer's side (per-cell TLAS partitions, BLAS prewarm) may be absent from a build: called only if bound.
	static const StringName set_cell = "instance_set_streaming_cell";
	static const StringName set_prewarm = "instance_set_rt_prewarm";
	static const bool has_cell = ClassDB::has_method("RenderingServer", set_cell);
	static const bool has_prewarm = ClassDB::has_method("RenderingServer", set_prewarm);
	if (!has_cell && !has_prewarm) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	LocalVector<Node *> stack;
	stack.push_back(p_actor);
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
		if (gi && gi->get_instance().is_valid()) {
			if (has_cell) {
				rs->call(set_cell, gi->get_instance(), p_cell);
			}
			if (has_prewarm) {
				// Loaded cells sit inside their reach: their originals show soon, so their BLASes build ahead under the
				// renderer's per-frame budget instead of all on the switch frame. Freed with the instance on unload.
				rs->call(set_prewarm, gi->get_instance(), true);
			}
		}
		for (int i = 0; i < n->get_child_count(); i++) {
			stack.push_back(n->get_child(i));
		}
	}
}

void WorldPartition3D::_release_holds() {
	_set_holds(HashSet<ObjectID>());
}

static uint64_t _thread_cpu_usec() {
#if defined(__unix__) || defined(__APPLE__)
	struct timespec ts;
	if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0) {
		return uint64_t(ts.tv_sec) * 1000000 + uint64_t(ts.tv_nsec) / 1000;
	}
#endif
	return 0;
}

void WorldPartition3D::_update() {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const uint64_t cpu0 = _thread_cpu_usec(); // the thread's own time: wall time also counts preemption
	frame++;
	Dictionary phases;
	uint64_t t_phase = t0;
	uint64_t c_phase = cpu0;
	auto phase = [&](const char *p_name) {
		const uint64_t t = OS::get_singleton()->get_ticks_usec();
		const uint64_t c = _thread_cpu_usec();
		phases[p_name] = int64_t(t - t_phase);
		phase_cpu_total[p_name] = int64_t(phase_cpu_total.get(p_name, 0)) + int64_t(c - c_phase); // summed CPU time per phase
		if (int64_t(c - c_phase) > int64_t(phase_cpu_max.get(p_name, 0))) {
			phase_cpu_max[p_name] = int64_t(c - c_phase);
		}
		t_phase = t;
		c_phase = c;
	};

	// Loads finished on the workers.
	int claimed = 0;
	for (uint32_t idx : active_cells) {
		Cell &c = cells[idx];
		if (c.state == CELL_LOADING && c.job) {
			// Claiming a read connects its resources' signals on this thread: one a frame at least, then while the
			// budget lasts (a teleport finishes several reads at once).
			if (claimed > 0 && frame_budget_usec > 0 && OS::get_singleton()->get_ticks_usec() - t0 > uint64_t(frame_budget_usec)) {
				break;
			}
			const bool was_read = c.job->requested;
			_advance_load(c, false);
			claimed += (was_read && (!c.job || !c.job->requested)) ? 1 : 0;
		}
	}
	_claim_abandoned(false);

	// Stand-in holds resolved ahead of need, a slice a frame, so a teleport does not resolve hundreds at once.
	for (int n = 0; n < 64 && holds_prewarmed < holds.size(); n++) {
		_resolve_hold(holds_prewarmed++);
	}

	phase("finish_jobs");
	// The views: StreamingSource3D nodes driving cells, and the camera with its reach stretched along its velocity.
	const Transform3D to_local = get_global_transform().affine_inverse();
	StreamingViews views;
	StreamingSource3D::read_all(StreamingSource3D::SYSTEM_CELLS, 1.0, to_local, views.views);
	Camera3D *cam = _view_camera();
	if (cam && cam->is_inside_tree()) {
		const Vector3 p = cam->get_global_position();
		const double dt = get_process_delta_time();
		if (view_has_last && dt > 0.0) {
			const Vector3 v = (p - view_last) / real_t(dt);
			if ((p - view_last).length() > 200.0) {
				view_velocity = Vector3(); // a cut or a teleport, not a speed
			} else {
				view_velocity = view_velocity.lerp(v, real_t(1.0 - Math::exp(-dt / 0.25)));
			}
		}
		view_last = p;
		view_has_last = true;
		StreamingView v;
		v.from = to_local.xform(p);
		v.to = to_local.xform(p + view_velocity * lead_time);
		v.reach = 1.0;
		v.scale = 1.0;
		views.views.push_back(v);
	}

	// Cells some view reaches, found through each grid's keys round the view (never a pass over every cell).
	phase("views_read");
	LocalVector<uint32_t> wanted;
	auto want = [&](uint32_t ci, real_t order) {
		Cell &c = cells[ci];
		if (c.wanted_frame != frame) {
			c.wanted_frame = frame;
			c.order = order;
			wanted.push_back(ci);
		} else {
			c.order = MIN(c.order, order);
		}
	};
	for (Grid &g : grids) {
		// A grid's answer holds while every view stays within its slack of where it was found (it was found with the
		// reach plus the slack), so far grids with wide cells are walked again only every few hundred metres.
		bool reuse = g.slack > 0.0 && g.cache_views.size() == views.views.size();
		for (uint32_t i = 0; reuse && i < views.views.size(); i++) {
			const StreamingView &v = views.views[i];
			const StreamingView &o = g.cache_views[i];
			reuse = v.reach == o.reach && v.scale == o.scale && v.priority == o.priority && _xz(v.from).distance_to(_xz(o.from)) <= g.slack && _xz(v.to).distance_to(_xz(o.to)) <= g.slack;
		}
		if (reuse) {
			for (const Pair<uint32_t, real_t> &w : g.cache) {
				want(w.first, w.second);
			}
			continue;
		}
		g.cache.clear();
		g.cache_views = views.views;
		const uint32_t first = wanted.size();
		for (const StreamingView &v : views.views) {
			const real_t reach = (v.scale > 0.0 ? g.reach_max * v.scale : v.reach) + g.slack;
			const Vector2 a = _xz(v.from), b = _xz(v.to);
			const Vector2 lo = a.min(b) - Vector2(reach, reach), hi = a.max(b) + Vector2(reach, reach);
			const Vector2i klo(int(Math::floor(lo.x / g.size)), int(Math::floor(lo.y / g.size)));
			const Vector2i khi(int(Math::floor(hi.x / g.size)), int(Math::floor(hi.y / g.size)));
			const int64_t span = int64_t(khi.x - klo.x + 1) * int64_t(khi.y - klo.y + 1);
			auto consider = [&](uint32_t ci) {
				Cell &c = cells[ci];
				const real_t r = (v.scale > 0.0 ? c.reach * v.scale : v.reach) + g.slack;
				const real_t d = v.distance_xz(c.rect);
				if (d > r) {
					return;
				}
				want(ci, real_t(v.priority) + real_t(0.999) * (r > 0.0 ? d / r : real_t(0.0)));
			};
			for (uint32_t ci : g.overflow) {
				consider(ci);
			}
			if (span > int64_t(g.cells.size())) {
				for (const KeyValue<Vector2i, uint32_t> &kv : g.cells) {
					consider(kv.value);
				}
			} else {
				for (int y = klo.y; y <= khi.y; y++) {
					for (int x = klo.x; x <= khi.x; x++) {
						const uint32_t *ci = g.cells.getptr(Vector2i(x, y));
						if (ci) {
							consider(*ci);
						}
					}
				}
			}
		}
		for (uint32_t i = first; i < wanted.size(); i++) {
			g.cache.push_back(Pair<uint32_t, real_t>(wanted[i], cells[wanted[i]].order));
		}
	}

	phase("views_wanted");
	// Cells no view keeps (past the reach plus the hysteresis) leave.
	for (uint32_t idx : active_cells) {
		Cell &c = cells[idx];
		if (c.wanted_frame == frame || c.state == CELL_REMOVING) {
			continue;
		}
		bool keep = false;
		for (const StreamingView &v : views.views) {
			const real_t r = (v.scale > 0.0 ? c.reach * v.scale : v.reach) * (1.0 + unload_hysteresis);
			if (v.distance_xz(c.rect) <= r) {
				keep = true;
				break;
			}
		}
		if (keep) {
			continue;
		}
		if (c.state == CELL_READY) {
			_free_job(c.job);
			c.job = nullptr;
			c.state = CELL_UNLOADED;
		} else if (c.state == CELL_ADDING || c.state == CELL_LOADED) {
			_free_detached(c.pending); // never in the tree
			c.state = CELL_REMOVING;
		}
		// LOADING: finishes on its worker, then leaves as READY next frame unless wanted again.
	}

	phase("unload_decide");
	// New loads, nearest and highest priority first, at most max_loading_cells in flight.
	// Stand-in cells (a few meshes each) have their own limit, four times max_loading_cells, so a jump that needs
	// hundreds of them settles in about as many frames as its actor cells and never queues them.
	int in_flight[2] = {};
	for (uint32_t idx : active_cells) {
		in_flight[cells[idx].stand_in ? 1 : 0] += cells[idx].state == CELL_LOADING ? 1 : 0;
	}
	LocalVector<uint32_t> to_load;
	for (uint32_t ci : wanted) {
		if (cells[ci].state == CELL_UNLOADED) {
			to_load.push_back(ci);
		}
	}
	struct ByOrder {
		const LocalVector<Cell> *cells;
		_FORCE_INLINE_ bool operator()(uint32_t a, uint32_t b) const { return (*cells)[a].order < (*cells)[b].order; }
	};
	if (to_load.size() > 1) {
		SortArray<uint32_t, ByOrder> sorter;
		sorter.compare.cells = &cells;
		sorter.sort(to_load.ptr(), to_load.size());
	}
	for (uint32_t ci : to_load) {
		int &n = in_flight[cells[ci].stand_in ? 1 : 0];
		if (n >= (cells[ci].stand_in ? max_loading_cells * 4 : max_loading_cells)) {
			continue;
		}
		_start_load(ci);
		n++;
	}

	phase("start_loads");
	// Activation, time-sliced: adds of wanted cells first (nearest first), then removals; at least one step a frame.
	LocalVector<uint32_t> adding, removing;
	for (uint32_t idx : active_cells) {
		const Cell &c = cells[idx];
		if ((c.state == CELL_READY || c.state == CELL_ADDING) && c.wanted_frame == frame) {
			adding.push_back(idx);
		} else if (c.state == CELL_ADDING) {
			adding.push_back(idx); // kept by the hysteresis: finish it
		} else if (c.state == CELL_REMOVING) {
			removing.push_back(idx);
		}
	}
	if (adding.size() > 1) {
		SortArray<uint32_t, ByOrder> sorter;
		sorter.compare.cells = &cells;
		sorter.sort(adding.ptr(), adding.size());
	}
	const uint64_t budget = uint64_t(frame_budget_usec);
	int steps = 0;
	auto has_time = [&]() {
		return steps == 0 || budget == 0 || OS::get_singleton()->get_ticks_usec() - t0 < budget;
	};
	for (uint32_t idx : adding) {
		Cell &c = cells[idx];
		while ((c.state == CELL_READY || c.state == CELL_ADDING) && has_time()) {
			_step_add(c);
			steps++;
		}
		if (!has_time()) {
			break;
		}
	}
	for (uint32_t idx : removing) {
		Cell &c = cells[idx];
		while (c.state == CELL_REMOVING && has_time()) {
			_step_remove(c);
			steps++;
		}
		if (!has_time()) {
			break;
		}
	}

	phase("activate");
	// Stand-ins of wanted cells not fully in are held while a view is inside their switch distance (where the
	// originals would show), so a half added or missing cell is never seen; elsewhere they show anyway.
	HashSet<ObjectID> hold;
	unsettled = 0;
	for (uint32_t ci : wanted) {
		Cell &c = cells[ci];
		if (c.state == CELL_LOADED) {
			continue;
		}
		unsettled++;
		for (uint32_t hi : c.hold) {
			const HoldNode *h = _resolve_hold(hi);
			if (!h || hold.has(h->id)) {
				continue;
			}
			for (const StreamingView &v : views.views) {
				if (v.from.distance_to(h->center) < h->reach) {
					hold.insert(h->id);
					break;
				}
			}
		}
	}
	phase("holds_resolve");
	if (!held_saved) {
		_set_holds(hold);
	}
	phase("holds_set");
	held_frames += hold.is_empty() ? 0 : 1;
	// Every hold is inside a switch distance now: each one shows a stand-in where originals were due.
	held_near = held.size();
	held_near_frames += held_near > 0 ? 1 : 0;

	phase("holds_near");
	// Unloaded cells leave the active list.
	for (int64_t i = int64_t(active_cells.size()) - 1; i >= 0; i--) {
		Cell &c = cells[active_cells[i]];
		if (c.state == CELL_UNLOADED) {
			c.active = false;
			active_cells.remove_at_unordered(i);
		}
	}
	for (uint32_t ci : wanted) {
		Cell &c = cells[ci];
		if (!c.active && c.state != CELL_UNLOADED) {
			c.active = true;
			active_cells.push_back(ci);
		}
	}

	phase("active_list");
	last_usec = OS::get_singleton()->get_ticks_usec() - t0;
	last_cpu_usec = _thread_cpu_usec() - cpu0;
	if (last_usec > max_usec) {
		max_usec = last_usec;
		max_phases = phases; // where the worst update spent its time
	}
}

void WorldPartition3D::flush() {
	ERR_FAIL_COND(!built || !is_inside_tree());
	const int saved = frame_budget_usec;
	frame_budget_usec = 0; // no limit
	for (int guard = 0; guard < 100000; guard++) {
		_update();
		bool loading = false;
		for (uint32_t idx : active_cells) {
			Cell &c = cells[idx];
			if (c.state == CELL_LOADING && c.job) {
				_advance_load(c, true);
				loading = true;
			}
		}
		bool busy = loading;
		for (uint32_t idx : active_cells) {
			const CellState s = cells[idx].state;
			busy = busy || s == CELL_READY || s == CELL_ADDING || s == CELL_REMOVING || s == CELL_LOADING;
		}
		if (unsettled == 0 && !busy) {
			break;
		}
	}
	frame_budget_usec = saved;
}

void WorldPartition3D::_load_all_now() {
	_unload_all_now();
	if (!built) {
		_build_runtime();
	}
	for (uint32_t i = 0; i < cells.size(); i++) {
		Cell &c = cells[i];
		LoadJob job;
		job.file = c.file;
		const Ref<Resource> res = ResourceLoader::load(c.file);
		job.geo = res;
		job.scene = job.geo.is_valid() ? job.geo->nodes : Ref<PackedScene>(res);
		if (job.geo.is_null() && job.scene.is_null()) {
			continue;
		}
		_prepare_spawn(c, job.spawn);
		uint64_t t = OS::get_singleton()->get_ticks_usec();
		_load_task(&job);
		uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		// Measured apart: what streaming does on a worker (instantiation) and on the main thread (the rest).
		resident_usec[0] += t2 - t; // instantiate nodes + make data instances
		if (!job.root) {
			continue;
		}
		c.root = Object::cast_to<Node3D>(job.root);
		_get_holder()->add_child(job.root);
		t = OS::get_singleton()->get_ticks_usec();
		for (Node *a : job.actors) {
			job.root->add_child(a);
			if (path_tracing_cells) {
				_tag_rt_cell(a, c.rt_cell);
			}
			actors_resident++;
		}
		t2 = OS::get_singleton()->get_ticks_usec();
		resident_usec[1] += t2 - t; // node actors into the tree
		c.geo = job.geo;
		c.instances = job.instances;
		fast_instances += c.instances.size();
		c.bodies = job.bodies;
		fast_bodies += c.bodies.size();
		const RID space = get_world_3d()->get_space();
		for (const RID &b : c.bodies) {
			PhysicsServer3D::get_singleton()->body_set_space(b, space);
		}
		c.bodies_in = c.bodies.size();
		if (c.geo.is_valid()) {
			_swap_stand_ins(c, c.geo->stand_in_nodes.size());
		}
		resident_usec[2] += OS::get_singleton()->get_ticks_usec() - t2; // data bodies, stand-in meshes
		c.state = CELL_LOADED;
		c.active = true;
		active_cells.push_back(i);
	}
}

void WorldPartition3D::_unload_all_now() {
	for (uint32_t idx : active_cells) {
		Cell &c = cells[idx];
		if (c.job) {
			_free_job(c.job);
			c.job = nullptr;
		}
		for (Node *a : c.pending) {
			memdelete(a);
		}
		c.pending.clear();
		_free_rids(c.instances, c.bodies, 0);
		_swap_stand_ins(c, 0);
		c.geo.unref();
		if (c.root) {
			actors_resident -= c.root->get_child_count();
			if (c.root->get_parent()) {
				c.root->get_parent()->remove_child(c.root);
			}
			memdelete(c.root);
			c.root = nullptr;
		}
		c.state = CELL_UNLOADED;
		c.active = false;
	}
	active_cells.clear();
	actors_resident = 0;
	_release_holds();
	_claim_abandoned(true);
}

bool WorldPartition3D::is_settled() const {
	return unsettled == 0;
}

int WorldPartition3D::get_cell_state(int p_cell) const {
	ERR_FAIL_INDEX_V(p_cell, (int)cells.size(), CELL_UNLOADED);
	return cells[p_cell].state;
}

Dictionary WorldPartition3D::get_streaming_stats() const {
	Dictionary d;
	int counts[6] = {};
	for (uint32_t idx : active_cells) {
		counts[cells[idx].state]++;
	}
	d["cells"] = (int)cells.size();
	d["loading"] = counts[CELL_LOADING];
	d["ready"] = counts[CELL_READY];
	d["adding"] = counts[CELL_ADDING];
	d["loaded"] = counts[CELL_LOADED];
	d["removing"] = counts[CELL_REMOVING];
	d["held_stand_ins"] = (int)held.size();
	d["fast_instances"] = fast_instances;
	d["stand_ins_resident"] = stand_ins_resident;
	d["fast_bodies"] = fast_bodies;
	d["resident_usec"] = vformat("instantiate+instances %d, add nodes %d, bodies %d", resident_usec[0], resident_usec[1], resident_usec[2]);
	d["unsettled"] = unsettled;
	d["actors_resident"] = actors_resident;
	d["last_usec"] = (int64_t)last_usec;
	d["last_cpu_usec"] = (int64_t)last_cpu_usec;
	d["max_usec"] = (int64_t)max_usec;
	d["max_phases"] = max_phases;
	d["phase_cpu_total"] = phase_cpu_total;
	d["phase_cpu_max"] = phase_cpu_max;
	d["loads"] = (int64_t)loads;
	d["unloads"] = (int64_t)unloads;
	d["held_frames"] = (int64_t)held_frames;
	d["held_near"] = held_near;
	d["held_near_frames"] = (int64_t)held_near_frames;
	return d;
}

void WorldPartition3D::reset_streaming_stats() {
	max_usec = 0;
	max_phases = Dictionary();
	phase_cpu_total = Dictionary();
	phase_cpu_max = Dictionary();
	loads = 0;
	unloads = 0;
	held_frames = 0;
	held_near_frames = 0;
}

void WorldPartition3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process_internal(true);
		} break;
		case NOTIFICATION_ENTER_TREE: {
			set_notify_transform(true); // data geometry follows this node
			if (!cells_data.is_empty() && !built) {
				_build_runtime();
			}
			if (built && !streaming && active_cells.is_empty()) {
				_load_all_now();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			// Jobs finish; what is loaded stays with the node.
			for (uint32_t idx : active_cells) {
				Cell &c = cells[idx];
				if (c.state == CELL_LOADING && c.job) {
					_advance_load(c, true);
				}
			}
			_release_holds();
			view_has_last = false;
			if (fast_instances > 0 || fast_bodies > 0) {
				_unload_all_now(); // data geometry lives in the world, not the tree: it leaves with the node
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			_update_fast_transforms();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_fast_visibility();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (built && streaming && !cells.is_empty()) {
				_update();
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			// Before Node frees the children: finish the workers and free what never entered the tree.
			free_now = true;
			for (uint32_t idx : active_cells) {
				Cell &c = cells[idx];
				if (c.job) {
					_free_job(c.job);
					c.job = nullptr;
				}
				for (Node *a : c.pending) {
					memdelete(a);
				}
				c.pending.clear();
				_free_rids(c.instances, c.bodies, 0);
				c.root = nullptr; // in the tree: freed with it
			}
			active_cells.clear();
			held.clear();
			_claim_abandoned(true);
		} break;
		case NOTIFICATION_EDITOR_PRE_SAVE: {
			held_saved = true; // the scene saves the stand-ins' own switch distances
			_release_holds();
			// And streamed stand-ins out: their meshes live in their cells, never in the scene.
			for (uint32_t idx : active_cells) {
				Cell &c = cells[idx];
				c.saved_stand_ins = c.stand_ins_in;
				_swap_stand_ins(c, 0);
			}
		} break;
		case NOTIFICATION_EDITOR_POST_SAVE: {
			held_saved = false;
			for (uint32_t idx : active_cells) {
				Cell &c = cells[idx];
				_swap_stand_ins(c, c.saved_stand_ins);
				c.saved_stand_ins = 0;
			}
		} break;
	}
}

void WorldPartition3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cell_path", "path"), &WorldPartition3D::set_cell_path);
	ClassDB::bind_method(D_METHOD("get_cell_path"), &WorldPartition3D::get_cell_path);
	ClassDB::bind_method(D_METHOD("set_streaming", "enable"), &WorldPartition3D::set_streaming);
	ClassDB::bind_method(D_METHOD("is_streaming"), &WorldPartition3D::is_streaming);
	ClassDB::bind_method(D_METHOD("set_loading_range", "range"), &WorldPartition3D::set_loading_range);
	ClassDB::bind_method(D_METHOD("get_loading_range"), &WorldPartition3D::get_loading_range);
	ClassDB::bind_method(D_METHOD("set_lead_time", "seconds"), &WorldPartition3D::set_lead_time);
	ClassDB::bind_method(D_METHOD("get_lead_time"), &WorldPartition3D::get_lead_time);
	ClassDB::bind_method(D_METHOD("set_unload_hysteresis", "fraction"), &WorldPartition3D::set_unload_hysteresis);
	ClassDB::bind_method(D_METHOD("get_unload_hysteresis"), &WorldPartition3D::get_unload_hysteresis);
	ClassDB::bind_method(D_METHOD("set_max_loading_cells", "count"), &WorldPartition3D::set_max_loading_cells);
	ClassDB::bind_method(D_METHOD("get_max_loading_cells"), &WorldPartition3D::get_max_loading_cells);
	ClassDB::bind_method(D_METHOD("set_frame_budget_usec", "usec"), &WorldPartition3D::set_frame_budget_usec);
	ClassDB::bind_method(D_METHOD("get_frame_budget_usec"), &WorldPartition3D::get_frame_budget_usec);
	ClassDB::bind_method(D_METHOD("set_fast_geometry", "enable"), &WorldPartition3D::set_fast_geometry);
	ClassDB::bind_method(D_METHOD("is_fast_geometry"), &WorldPartition3D::is_fast_geometry);
	ClassDB::bind_method(D_METHOD("set_stream_stand_ins", "enable"), &WorldPartition3D::set_stream_stand_ins);
	ClassDB::bind_method(D_METHOD("is_stream_stand_ins"), &WorldPartition3D::is_stream_stand_ins);
	ClassDB::bind_method(D_METHOD("set_occluder_distance", "distance"), &WorldPartition3D::set_occluder_distance);
	ClassDB::bind_method(D_METHOD("get_occluder_distance"), &WorldPartition3D::get_occluder_distance);
	ClassDB::bind_method(D_METHOD("get_body_actor", "body"), &WorldPartition3D::get_body_actor);
	ClassDB::bind_method(D_METHOD("set_path_tracing_cells", "enable"), &WorldPartition3D::set_path_tracing_cells);
	ClassDB::bind_method(D_METHOD("is_path_tracing_cells"), &WorldPartition3D::is_path_tracing_cells);
	ClassDB::bind_method(D_METHOD("set_cells_data", "cells"), &WorldPartition3D::set_cells_data);
	ClassDB::bind_method(D_METHOD("get_cells_data"), &WorldPartition3D::get_cells_data);
	ClassDB::bind_method(D_METHOD("is_partitioned"), &WorldPartition3D::is_partitioned);
	ClassDB::bind_method(D_METHOD("partition"), &WorldPartition3D::partition);
	ClassDB::bind_method(D_METHOD("restore"), &WorldPartition3D::restore);
	ClassDB::bind_method(D_METHOD("flush"), &WorldPartition3D::flush);
	ClassDB::bind_method(D_METHOD("is_settled"), &WorldPartition3D::is_settled);
	ClassDB::bind_method(D_METHOD("get_streaming_stats"), &WorldPartition3D::get_streaming_stats);
	ClassDB::bind_method(D_METHOD("reset_streaming_stats"), &WorldPartition3D::reset_streaming_stats);
	ClassDB::bind_method(D_METHOD("get_cell_count"), &WorldPartition3D::get_cell_count);
	ClassDB::bind_method(D_METHOD("get_cell_state", "cell"), &WorldPartition3D::get_cell_state);
	ClassDB::bind_method(D_METHOD("_get_partition_button"), &WorldPartition3D::_get_partition_button);
	ClassDB::bind_method(D_METHOD("_get_restore_button"), &WorldPartition3D::_get_restore_button);

	ADD_GROUP("Streaming", "");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "cell_path", PROPERTY_HINT_DIR), "set_cell_path", "get_cell_path");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "streaming"), "set_streaming", "is_streaming");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "loading_range", PROPERTY_HINT_RANGE, "0,4096,1,or_greater,suffix:m"), "set_loading_range", "get_loading_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lead_time", PROPERTY_HINT_RANGE, "0,30,0.1,or_greater,suffix:s"), "set_lead_time", "get_lead_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "unload_hysteresis", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_unload_hysteresis", "get_unload_hysteresis");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_loading_cells", PROPERTY_HINT_RANGE, "1,64,1"), "set_max_loading_cells", "get_max_loading_cells");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "frame_budget_usec", PROPERTY_HINT_RANGE, "0,16000,100,suffix:us"), "set_frame_budget_usec", "get_frame_budget_usec");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "path_tracing_cells"), "set_path_tracing_cells", "is_path_tracing_cells");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fast_geometry"), "set_fast_geometry", "is_fast_geometry");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "stream_stand_ins"), "set_stream_stand_ins", "is_stream_stand_ins");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "occluder_distance", PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m"), "set_occluder_distance", "get_occluder_distance");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "partition_button", PROPERTY_HINT_TOOL_BUTTON, "Partition,MeshLibrary", PROPERTY_USAGE_EDITOR), "", "_get_partition_button");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "restore_button", PROPERTY_HINT_TOOL_BUTTON, "Restore Actors,Reload", PROPERTY_USAGE_EDITOR), "", "_get_restore_button");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "cells_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_cells_data", "get_cells_data");

	BIND_ENUM_CONSTANT(CELL_UNLOADED);
	BIND_ENUM_CONSTANT(CELL_LOADING);
	BIND_ENUM_CONSTANT(CELL_READY);
	BIND_ENUM_CONSTANT(CELL_ADDING);
	BIND_ENUM_CONSTANT(CELL_LOADED);
	BIND_ENUM_CONSTANT(CELL_REMOVING);
}
