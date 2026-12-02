/**************************************************************************/
/*  world_anchor_gizmo.cpp                                                */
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

#include "world_anchor_gizmo.h"

#include "core/object/class_db.h"
#include "editor/editor_undo_redo_manager.h"
#include "modules/world/editor/world_mask_paint_plugin.h"
#include "scene/3d/camera_3d.h"

WorldAnchorGizmoPlugin::WorldAnchorGizmoPlugin() {
	create_material("anchor_disc", Color(0.55, 0.9, 0.35));
	create_handle_material("handles");
}

void WorldAnchorGizmoPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("replace_disc", "field", "from", "to"), &WorldAnchorGizmoPlugin::replace_disc);
}

static Array _species(Node3D *p_field) {
	const Ref<Resource> biome = p_field ? p_field->get("biome") : Variant();
	return biome.is_valid() ? Array(biome->call("get_species")) : Array();
}

Vector<Vector3> WorldAnchorGizmoPlugin::_discs(Node3D *p_field) {
	Vector<Vector3> out;
	for (const Variant &v : _species(p_field)) {
		const Ref<Resource> sp = v;
		if (sp.is_null()) {
			continue;
		}
		const PackedVector3Array a = sp->get("patch_anchors");
		for (const Vector3 &d : a) {
			if (!out.has(d)) {
				out.push_back(d);
			}
		}
	}
	return out;
}

void WorldAnchorGizmoPlugin::_replace(Node3D *p_field, const Vector3 &p_from, const Vector3 &p_to) {
	for (const Variant &v : _species(p_field)) {
		const Ref<Resource> sp = v;
		if (sp.is_null()) {
			continue;
		}
		PackedVector3Array a = sp->get("patch_anchors");
		const int i = a.find(p_from);
		if (i >= 0) {
			a.set(i, p_to);
			sp->set("patch_anchors", a);
		}
	}
	const Ref<Resource> biome = p_field->get("biome");
	if (biome.is_valid()) {
		biome->emit_changed(); // the field places again with the moved disc
	}
	p_field->update_gizmos();
}

void WorldAnchorGizmoPlugin::replace_disc(Node *p_field, const Vector3 &p_from, const Vector3 &p_to) {
	Node3D *f = Object::cast_to<Node3D>(p_field);
	if (f) {
		_replace(f, p_from, p_to);
	}
}

bool WorldAnchorGizmoPlugin::has_gizmo(Node3D *p_spatial) {
	return p_spatial && p_spatial->is_class("VegetationField3D");
}

void WorldAnchorGizmoPlugin::redraw(EditorNode3DGizmo *p_gizmo) {
	p_gizmo->clear();
	Node3D *f = p_gizmo->get_node_3d();
	const Vector<Vector3> discs = _discs(f);
	if (discs.is_empty()) {
		return;
	}
	const Transform3D to_local = f->get_global_transform().affine_inverse();
	const int SEG = 48;
	Vector<Vector3> lines;
	Vector<Vector3> handles;
	Vector<int> ids;
	for (int d = 0; d < discs.size(); d++) {
		const Vector3 &a = discs[d];
		Vector3 prev;
		for (int i = 0; i <= SEG; i++) {
			const float t = Math::TAU * i / SEG;
			Vector3 p(a.x + a.z * Math::cos(t), 0.0f, a.y + a.z * Math::sin(t));
			p.y = WorldMaskPaintPlugin::ground_height(f, p) + 0.3f;
			p = to_local.xform(p);
			if (i > 0) {
				lines.push_back(prev);
				lines.push_back(p);
			}
			prev = p;
		}
		Vector3 c(a.x, 0.0f, a.y);
		c.y = WorldMaskPaintPlugin::ground_height(f, c) + 0.3f;
		Vector3 r(a.x + a.z, 0.0f, a.y);
		r.y = WorldMaskPaintPlugin::ground_height(f, r) + 0.3f;
		handles.push_back(to_local.xform(c));
		ids.push_back(d * 2);
		handles.push_back(to_local.xform(r));
		ids.push_back(d * 2 + 1);
	}
	p_gizmo->add_lines(lines, get_material("anchor_disc", p_gizmo));
	p_gizmo->add_handles(handles, get_material("handles", p_gizmo), ids);
}

String WorldAnchorGizmoPlugin::get_handle_name(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	return p_id % 2 == 0 ? TTR("Anchor Position") : TTR("Anchor Radius");
}

Variant WorldAnchorGizmoPlugin::get_handle_value(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	const Vector<Vector3> discs = _discs(p_gizmo->get_node_3d());
	return p_id / 2 < discs.size() ? Variant(discs[p_id / 2]) : Variant();
}

void WorldAnchorGizmoPlugin::set_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, Camera3D *p_camera, const Point2 &p_point) {
	Node3D *f = p_gizmo->get_node_3d();
	const Vector<Vector3> discs = _discs(f);
	if (p_id / 2 >= discs.size()) {
		return;
	}
	Vector3 hit;
	if (!WorldMaskPaintPlugin::ground_hit(f, p_camera, p_point, hit)) {
		return;
	}
	const Vector3 from = discs[p_id / 2];
	Vector3 to = from;
	if (p_id % 2 == 0) {
		to.x = hit.x;
		to.y = hit.z;
	} else {
		to.z = MAX(Vector2(hit.x - from.x, hit.z - from.y).length(), 1.0f);
	}
	_replace(f, from, to);
}

void WorldAnchorGizmoPlugin::commit_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, const Variant &p_restore, bool p_cancel) {
	Node3D *f = p_gizmo->get_node_3d();
	const Vector<Vector3> discs = _discs(f);
	if (p_id / 2 >= discs.size() || p_restore.get_type() != Variant::VECTOR3) {
		return;
	}
	const Vector3 now = discs[p_id / 2];
	const Vector3 before = p_restore;
	if (p_cancel) {
		_replace(f, now, before);
		return;
	}
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(p_id % 2 == 0 ? TTR("Move Anchor") : TTR("Resize Anchor"), UndoRedo::MERGE_DISABLE, f);
	ur->add_do_method(this, "replace_disc", f, before, now);
	ur->add_undo_method(this, "replace_disc", f, now, before);
	ur->commit_action(false);
}
