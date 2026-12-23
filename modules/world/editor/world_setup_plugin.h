/**************************************************************************/
/*  world_setup_plugin.h                                                  */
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

#include "editor/plugins/editor_plugin.h"

class Label;
class MenuButton;
class WorldAnchorGizmoPlugin;

// Places a ready-made vegetation setup on a plant field (docs/ideas/editor-tools.md, I): "Place Setup" in the 3D
// toolbar of a selected VegetationField3D lists the setups (VegetationSetup, owned by the vegetation module). Choosing
// one builds it (under a progress dialog: its meshes are built at once), gives the field its species and mix and sets
// the shared systems' settings through their own nodes; one undo puts the field and those settings back.
// Choosing a setup builds it, then a click on the ground drops it inside an outline there (Esc or RMB cancels).
class WorldSetupPlugin : public EditorPlugin {
	GDCLASS(WorldSetupPlugin, EditorPlugin);

	enum {
		SETUP_BAMBOO_MEADOW,
	};

	ObjectID field;
	MenuButton *menu = nullptr;
	Label *hint = nullptr;
	int pending = -1; // the setup chosen in the menu, waiting for a click on the ground
	Ref<WorldAnchorGizmoPlugin> anchors;
	HashMap<int, Ref<Resource>> built; // each setup built once a session: re-placing it costs no rebuild

	Ref<Resource> _build(int p_id);
	void _menu_id(int p_id);
	void _apply(Object *p_field, const Ref<Resource> &p_setup);
	void _restore(Object *p_field, const Dictionary &p_previous);
	void _set_pending(int p_id);
	void _warn_missing(const Dictionary &p_previous);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Places setup p_id on p_field over the whole field.
	void place(Object *p_field, int p_id);
	// Places setup p_id on p_field inside a new outline (a WorldFill3D box of DROP_SIZE) centred at p_at, as a click
	// after the menu does: the field then grows only inside it. The outline's curve reshapes it.
	void drop(Object *p_field, int p_id, const Vector3 &p_at);
	static constexpr float DROP_SIZE = 40.0f; // m: a few grove patches across

	virtual EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;

	virtual String get_plugin_name() const override { return "WorldSetup"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;

	WorldSetupPlugin();
};
