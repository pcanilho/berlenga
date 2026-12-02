/**************************************************************************/
/*  world_sun_plugin.cpp                                                  */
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

#include "world_sun_plugin.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/separator.h"

Basis WorldSunPlugin::basis_from_sun(const Vector3 &p_to_sun) {
	const Vector3 d = p_to_sun.normalized();
	const Vector3 up = Math::abs(d.y) > 0.999f ? Vector3(0, 0, -1) : Vector3(0, 1, 0);
	return Basis::looking_at(-d, up);
}

static Vector3 _flat_forward(const Vector3 &p_view_dir) {
	Vector3 f(p_view_dir.x, 0.0f, p_view_dir.z);
	return f.length_squared() < 1e-8f ? Vector3(0, 0, -1) : f.normalized();
}

Vector3 WorldSunPlugin::sun_from_view(const Vector3 &p_view_dir, float p_heading_deg, float p_elevation_deg) {
	// Right of the view is forward x up; turning towards it is a negative turn about +Y.
	const Vector3 h = _flat_forward(p_view_dir).rotated(Vector3(0, 1, 0), -Math::deg_to_rad(p_heading_deg));
	const float e = Math::deg_to_rad(p_elevation_deg);
	return (h * Math::cos(e) + Vector3(0, 1, 0) * Math::sin(e)).normalized();
}

Vector2 WorldSunPlugin::view_angles(const Vector3 &p_view_dir, const Vector3 &p_to_sun) {
	const Vector3 f = _flat_forward(p_view_dir);
	const Vector3 right = f.cross(Vector3(0, 1, 0));
	const Vector3 d = p_to_sun.normalized();
	const float heading = Math::rad_to_deg(Math::atan2(d.dot(right), d.dot(f)));
	const float elevation = Math::rad_to_deg(Math::asin(CLAMP(d.y, -1.0f, 1.0f)));
	return Vector2(heading, elevation);
}

// The sun: the selected light, or the one a selected weather map reads (sun_light), else the edited scene's first
// directional light.
DirectionalLight3D *WorldSunPlugin::_sun() const {
	if (DirectionalLight3D *l = Object::cast_to<DirectionalLight3D>(node)) {
		return l;
	}
	if (node && node->is_class("WeatherMap3D")) {
		const NodePath path = node->get("sun_light");
		if (DirectionalLight3D *l = Object::cast_to<DirectionalLight3D>(node->get_node_or_null(path))) {
			return l;
		}
	}
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	if (!root) {
		return nullptr;
	}
	TypedArray<Node> lights = root->find_children("*", "DirectionalLight3D", true, true);
	return lights.is_empty() ? nullptr : Object::cast_to<DirectionalLight3D>(lights[0]);
}

Node *WorldSunPlugin::_weather() const {
	if (node && node->is_class("WeatherMap3D")) {
		return node;
	}
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	if (!root) {
		return nullptr;
	}
	TypedArray<Node> maps = root->find_children("*", "WeatherMap3D", true, true);
	return maps.is_empty() ? nullptr : Object::cast_to<Node>(maps[0]);
}

bool WorldSunPlugin::_aim(Camera3D *p_camera, const Vector2 &p_screen, bool p_behind_cloud) {
	DirectionalLight3D *sun = _sun();
	if (!sun) {
		return false;
	}
	Vector3 to_sun = p_camera->project_ray_normal(p_screen);
	const Vector3 view = -p_camera->get_global_transform().basis.get_column(2);
	if (to_sun.y < 0.0f) {
		to_sun.y = 0.0f; // the sun stays at or above the horizon
		to_sun = to_sun.length_squared() < 1e-8f ? Vector3(0, 0, -1) : to_sun.normalized();
	}
	if (p_behind_cloud) {
		Node *weather = _weather();
		if (weather && weather->has_method("find_sun_behind_cloud")) {
			const Vector2 at = view_angles(view, to_sun);
			const Vector3 eye = p_camera->get_global_position();
			const Vector2 found = weather->call("find_sun_behind_cloud", eye, view, Vector2(at.x - 12.0f, at.x + 12.0f), Vector2(MAX(at.y - 8.0f, 1.0f), at.y + 8.0f));
			const Vector3 cloud_dir = sun_from_view(view, found.x, found.y);
			// The cover where a ray towards the sun meets the cloud base, as the query reads it.
			const float rise = MAX(float(weather->call("get_cloud_base_now")) - float(eye.y), 1.0f);
			auto cover = [&](const Vector3 &p_dir) -> float {
				const Vector3 flat = Vector3(p_dir.x, 0.0f, p_dir.z).normalized();
				const float run = rise / Math::tan(Math::asin(CLAMP(float(p_dir.y), 0.01f, 1.0f)));
				return weather->call("get_cloud_cover_at", eye + flat * run);
			};
			// No thicker cloud near there (a clear sky): the sun stays where pointed.
			if (cover(cloud_dir) > cover(to_sun) + 0.01f) {
				to_sun = cloud_dir;
			}
		} else if (!warned_query) {
			warned_query = true;
			WARN_PRINT("Point Sun: no WeatherMap3D with find_sun_behind_cloud in the scene; the sun goes where pointed.");
		}
	}
	Transform3D xf = sun->get_global_transform();
	xf.basis = basis_from_sun(to_sun).scaled(xf.basis.get_scale());
	sun->set_global_transform(xf);
	_update_readout();
	return true;
}

void WorldSunPlugin::_update_readout() {
	DirectionalLight3D *sun = _sun();
	if (!sun) {
		readout->set_text(TTR("No sun"));
		return;
	}
	const Vector3 d = sun->get_global_transform().basis.get_column(2).normalized(); // towards the sun
	float az = Math::rad_to_deg(Math::atan2(d.x, -d.z)); // from north (-Z), clockwise towards +X
	if (az < 0.0f) {
		az += 360.0f;
	}
	readout->set_text(vformat(TTR(String::utf8("Sun %d° · %d° up")), int(Math::round(az)), int(Math::round(Math::rad_to_deg(Math::asin(CLAMP(d.y, -1.0f, 1.0f)))))));
}

void WorldSunPlugin::_set_light_transform(Object *p_light, const Transform3D &p_xf) {
	Node3D *l = Object::cast_to<Node3D>(p_light);
	ERR_FAIL_NULL(l);
	l->set_global_transform(p_xf);
	_update_readout();
}

void WorldSunPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_set_light_transform", "light", "transform"), &WorldSunPlugin::_set_light_transform);
}

bool WorldSunPlugin::handles(Object *p_object) const {
	return Object::cast_to<DirectionalLight3D>(p_object) || (p_object && p_object->is_class("WeatherMap3D"));
}

void WorldSunPlugin::edit(Object *p_object) {
	Node3D *next = Object::cast_to<Node3D>(p_object);
	if (next != node) {
		point_button->set_pressed(false);
		dragging = false;
	}
	node = next;
	if (node) {
		_update_readout();
	}
}

void WorldSunPlugin::make_visible(bool p_visible) {
	toolbar->set_visible(p_visible);
	if (!p_visible) {
		point_button->set_pressed(false);
		dragging = false;
	}
}

EditorPlugin::AfterGUIInput WorldSunPlugin::forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	if (!node || !point_button->is_pressed()) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			DirectionalLight3D *sun = _sun();
			if (!sun) {
				return EditorPlugin::AFTER_GUI_INPUT_PASS;
			}
			dragging = true;
			drag_light = sun->get_instance_id();
			drag_start = sun->get_global_transform();
			_aim(p_camera, mb->get_position(), mb->is_shift_pressed());
		} else if (dragging) {
			dragging = false;
			Node3D *sun = Object::cast_to<Node3D>(ObjectDB::get_instance(drag_light));
			if (sun) {
				EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
				ur->create_action(TTR("Point Sun"), UndoRedo::MERGE_DISABLE, sun);
				ur->add_do_method(this, "_set_light_transform", sun, sun->get_global_transform());
				ur->add_undo_method(this, "_set_light_transform", sun, drag_start);
				ur->commit_action(false);
			}
		}
		return EditorPlugin::AFTER_GUI_INPUT_STOP;
	}
	if (mb.is_valid() && mb->get_button_index() == MouseButton::RIGHT && mb->is_pressed() && dragging) {
		// Right-click drops the drag: the sun goes back.
		dragging = false;
		if (Node3D *sun = Object::cast_to<Node3D>(ObjectDB::get_instance(drag_light))) {
			sun->set_global_transform(drag_start);
			_update_readout();
		}
		return EditorPlugin::AFTER_GUI_INPUT_STOP;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && dragging) {
		_aim(p_camera, mm->get_position(), mm->is_shift_pressed());
		return EditorPlugin::AFTER_GUI_INPUT_STOP;
	}
	return EditorPlugin::AFTER_GUI_INPUT_PASS;
}

WorldSunPlugin::WorldSunPlugin() {
	toolbar = memnew(HBoxContainer);
	toolbar->hide();
	toolbar->add_child(memnew(VSeparator));
	point_button = memnew(Button);
	point_button->set_text(TTRC("Point Sun"));
	point_button->set_toggle_mode(true);
	point_button->set_theme_type_variation("FlatButton");
	point_button->set_tooltip_text(TTRC("Drag in the view to put the sun where the cursor points.\nShift: behind the thickest cloud near there (the weather map's cloud deck).\nRMB: drop the drag."));
	toolbar->add_child(point_button);
	readout = memnew(Label);
	toolbar->add_child(readout);
	Node3DEditor::get_singleton()->add_control_to_menu_panel(toolbar);
}
