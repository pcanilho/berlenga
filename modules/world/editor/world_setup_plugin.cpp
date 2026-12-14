/**************************************************************************/
/*  world_setup_plugin.cpp                                                */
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

#include "world_setup_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_toaster.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "modules/terrain_deform/world_progress.h"
#include "modules/world/editor/world_anchor_gizmo.h"
#include "modules/world/editor/world_mask_paint_plugin.h"
#include "modules/world/world_exclusion_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"

// A static method another module binds (VegetationSetup's), called by name: the world module does not link to it.
static Variant _call_static(const StringName &p_class, const StringName &p_method, const Variant **p_args, int p_count) {
	MethodBind *mb = ClassDB::get_method(p_class, p_method);
	ERR_FAIL_NULL_V_MSG(mb, Variant(), vformat("No %s.%s in this build.", p_class, p_method));
	Callable::CallError ce;
	return mb->call(nullptr, p_args, p_count, ce);
}

WorldSetupPlugin::WorldSetupPlugin() {
	WorldProgress::start_freeze_watch(); // off unless BERLENGA_FREEZE_WATCH is set
	menu = memnew(MenuButton);
	menu->set_text(TTRC("Place Setup"));
	menu->set_flat(false);
	menu->set_theme_type_variation("FlatMenuButton");
	menu->set_tooltip_text(TTRC("Give this plant field a ready-made setup: its species, their surveyed mix and the shared systems' settings. One undo puts it back."));
	menu->get_popup()->add_item(TTRC("Bamboo Meadow"), SETUP_BAMBOO_MEADOW);
	menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &WorldSetupPlugin::_menu_id));
	menu->hide();
	Node3DEditor::get_singleton()->add_control_to_menu_panel(menu);
	hint = memnew(Label);
	hint->hide();
	Node3DEditor::get_singleton()->add_control_to_menu_panel(hint);
}

void WorldSetupPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("place", "field", "id"), &WorldSetupPlugin::place);
	ClassDB::bind_method(D_METHOD("drop", "field", "id", "at"), &WorldSetupPlugin::drop);
	ClassDB::bind_method(D_METHOD("_apply", "field", "setup"), &WorldSetupPlugin::_apply);
	ClassDB::bind_method(D_METHOD("_restore", "field", "previous"), &WorldSetupPlugin::_restore);
}

void WorldSetupPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			anchors.instantiate();
			add_node_3d_gizmo_plugin(anchors);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_node_3d_gizmo_plugin(anchors);
			anchors.unref();
		} break;
	}
}

bool WorldSetupPlugin::handles(Object *p_object) const {
	return p_object && p_object->is_class("VegetationField3D");
}

void WorldSetupPlugin::edit(Object *p_object) {
	field = handles(p_object) ? p_object->get_instance_id() : ObjectID();
}

void WorldSetupPlugin::make_visible(bool p_visible) {
	menu->set_visible(p_visible);
	if (!p_visible) {
		_set_pending(-1);
	}
}

void WorldSetupPlugin::_set_pending(int p_id) {
	pending = p_id;
	hint->set_visible(p_id >= 0);
	if (p_id >= 0) {
		hint->set_text(vformat(TTR("Click the ground to drop the %s (Esc or right-click: cancel)."), menu->get_popup()->get_item_text(menu->get_popup()->get_item_index(p_id))));
	}
}

EditorPlugin::AfterGUIInput WorldSetupPlugin::forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	if (pending < 0) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	const Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && k->get_keycode() == Key::ESCAPE) {
		_set_pending(-1);
		return EditorPlugin::AFTER_GUI_INPUT_STOP;
	}
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed()) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	if (mb->get_button_index() == MouseButton::RIGHT) {
		_set_pending(-1);
		return EditorPlugin::AFTER_GUI_INPUT_STOP;
	}
	Node3D *f = Object::cast_to<Node3D>(ObjectDB::get_instance(field));
	Vector3 at;
	if (mb->get_button_index() != MouseButton::LEFT || !f || !WorldMaskPaintPlugin::ground_hit(f, p_camera, mb->get_position(), at)) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	const int id = pending;
	_set_pending(-1);
	drop(f, id, at);
	return EditorPlugin::AFTER_GUI_INPUT_STOP;
}

Ref<Resource> WorldSetupPlugin::_build(int p_id) {
	if (const Ref<Resource> *r = built.getptr(p_id)) {
		return *r;
	}
	Ref<Resource> setup;
	switch (p_id) {
		case SETUP_BAMBOO_MEADOW: {
			// The groves' and sward's meshes are built in this one call: the dialog shows before it, not after.
			WorldProgress progress("world_setup", TTR("Bamboo Meadow"), 1);
			progress.show_now(TTR("Building the bamboo, shrub and sward meshes"));
			setup = _call_static("VegetationSetup", "make_bamboo_meadow", nullptr, 0);
		} break;
	}
	if (setup.is_valid()) {
		built.insert(p_id, setup);
	}
	return setup;
}

void WorldSetupPlugin::_apply(Object *p_field, const Ref<Resource> &p_setup) {
	if (p_field && p_setup.is_valid()) {
		p_setup->call("apply", p_field);
	}
}

void WorldSetupPlugin::_restore(Object *p_field, const Dictionary &p_previous) {
	const Variant f = p_field;
	const Variant prev = p_previous;
	const Variant *args[2] = { &f, &prev };
	_call_static("VegetationSetup", "restore", args, 2);
}

void WorldSetupPlugin::place(Object *p_field, int p_id) {
	ERR_FAIL_COND_MSG(!handles(p_field), "Needs a VegetationField3D.");
	const Ref<Resource> setup = _build(p_id);
	ERR_FAIL_COND_MSG(setup.is_null(), "The setup could not be built (is the vegetation module in this build?).");
	const Dictionary previous = setup->call("apply", p_field);
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(TTR("Place Setup"), UndoRedo::MERGE_DISABLE, p_field);
	ur->add_do_method(this, "_apply", p_field, setup);
	ur->add_undo_method(this, "_restore", p_field, previous);
	ur->commit_action(false); // applied above
	_warn_missing(previous);
}

void WorldSetupPlugin::drop(Object *p_field, int p_id, const Vector3 &p_at) {
	Node3D *f = Object::cast_to<Node3D>(p_field);
	ERR_FAIL_COND_MSG(!f || !handles(p_field) || !f->get_parent(), "Needs a VegetationField3D with a parent.");
	const Ref<Resource> setup = _build(p_id);
	ERR_FAIL_COND_MSG(setup.is_null(), "The setup could not be built (is the vegetation module in this build?).");
	Node *parent = f->get_parent();
	WorldFill3D *fill = memnew(WorldFill3D);
	fill->set_name(menu->get_popup()->get_item_text(menu->get_popup()->get_item_index(p_id)).to_pascal_case());
	fill->set_size(Vector2(DROP_SIZE, DROP_SIZE));
	fill->set_fade(DROP_SIZE * 0.1f);
	fill->set_field(NodePath(String("../") + f->get_name()));
	fill->set_position(parent->is_class("Node3D") ? Object::cast_to<Node3D>(parent)->to_local(p_at) : p_at);
	const Dictionary previous = setup->call("apply", p_field);
	Node *owner = EditorInterface::get_singleton()->get_edited_scene_root();
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(TTR("Drop Setup"), UndoRedo::MERGE_DISABLE, p_field);
	ur->add_do_method(this, "_apply", p_field, setup);
	ur->add_do_method(parent, "add_child", fill, true);
	ur->add_do_method(fill, "set_owner", owner);
	ur->add_do_reference(fill);
	ur->add_undo_method(parent, "remove_child", fill);
	ur->add_undo_method(this, "_restore", p_field, previous);
	parent->add_child(fill, true);
	fill->set_owner(owner);
	ur->commit_action(false); // done above
	_warn_missing(previous);
}

void WorldSetupPlugin::_warn_missing(const Dictionary &p_previous) {
	// Settings with no node to set them on: say so rather than leave them silently unset.
	const Array missing = p_previous.get("missing", Array());
	if (!missing.is_empty()) {
		PackedStringArray names;
		for (const Variant &m : missing) {
			names.push_back(m);
		}
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Setup placed. No %s in the scene: add one for its settings."), String(", ").join(names)), EditorToaster::SEVERITY_WARNING);
	}
}

void WorldSetupPlugin::_menu_id(int p_id) {
	if (ObjectDB::get_instance(field) && _build(p_id).is_valid()) {
		_set_pending(p_id); // built now (under its progress), dropped on the next click
	}
}
