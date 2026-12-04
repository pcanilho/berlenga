/**************************************************************************/
/*  world_anchor_gizmo.h                                                  */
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

#include "editor/scene/3d/node_3d_editor_gizmos.h"

// A plant field's anchored patches (PlantSpecies.patch_anchors: discs x, z, radius the species' patches always cover,
// such as the bamboo meadow's groves) drawn on the ground, each with a centre handle to move it and a rim handle to
// size it (docs/ideas/editor-tools.md, I). A disc shared by several species (a grove and its edge) moves for all of
// them; each drag is one undo step, and the field places again from its biome.
class WorldAnchorGizmoPlugin : public EditorNode3DGizmoPlugin {
	GDCLASS(WorldAnchorGizmoPlugin, EditorNode3DGizmoPlugin);

	// The distinct discs over the field's species, in order.
	static Vector<Vector3> _discs(Node3D *p_field);
	// Replaces disc p_from by p_to in every species of p_field that has it, then re-places the field.
	static void _replace(Node3D *p_field, const Vector3 &p_from, const Vector3 &p_to);

protected:
	static void _bind_methods();

public:
	virtual bool has_gizmo(Node3D *p_spatial) override;
	virtual String get_gizmo_name() const override { return "WorldAnchors"; }
	virtual int get_priority() const override { return -1; }
	virtual void redraw(EditorNode3DGizmo *p_gizmo) override;
	virtual String get_handle_name(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const override;
	virtual Variant get_handle_value(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const override;
	virtual void set_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, Camera3D *p_camera, const Point2 &p_point) override;
	virtual void commit_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, const Variant &p_restore, bool p_cancel = false) override;

	// For undo: sets disc p_from to p_to on the field.
	void replace_disc(Node *p_field, const Vector3 &p_from, const Vector3 &p_to);

	WorldAnchorGizmoPlugin();
};
