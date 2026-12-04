/**************************************************************************/
/*  world_sun_plugin.h                                                    */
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
#include "scene/3d/node_3d.h"

class Button;
class HBoxContainer;
class Label;
class DirectionalLight3D;

// Points the scene's sun in the 3D view (docs/ideas/editor-tools.md, K), after Unreal's Ctrl+L sun drag and Blender's
// Sun Position "Sync Sun to Texture": select the sun (a DirectionalLight3D) or the WeatherMap3D that reads it
// (sun_light), toggle "Point Sun", and drag in the view: the sun goes to the direction under the cursor. Shift puts it
// behind the thickest cloud near that direction (WeatherMap3D.find_sun_behind_cloud, owned by the weather). Each drag
// is one undo step.
class WorldSunPlugin : public EditorPlugin {
	GDCLASS(WorldSunPlugin, EditorPlugin);

	Node3D *node = nullptr;
	HBoxContainer *toolbar = nullptr;
	Button *point_button = nullptr;
	Label *readout = nullptr;
	bool dragging = false;
	ObjectID drag_light;
	Transform3D drag_start;
	bool warned_query = false;

	DirectionalLight3D *_sun() const;
	Node *_weather() const;
	bool _aim(Camera3D *p_camera, const Vector2 &p_screen, bool p_behind_cloud);
	void _update_readout();

public:
	// The basis of a directional light shining from p_to_sun (unit, towards the sun): its -Z is -p_to_sun.
	static Basis basis_from_sun(const Vector3 &p_to_sun);
	// The direction to the sun p_heading_deg right of p_view_dir's heading and p_elevation_deg above the horizon.
	static Vector3 sun_from_view(const Vector3 &p_view_dir, float p_heading_deg, float p_elevation_deg);
	// The inverse: p_to_sun's heading right of p_view_dir and its elevation, in degrees.
	static Vector2 view_angles(const Vector3 &p_view_dir, const Vector3 &p_to_sun);

protected:
	static void _bind_methods();
	void _set_light_transform(Object *p_light, const Transform3D &p_xf);

public:
	virtual String get_plugin_name() const override { return "WorldSun"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;

	WorldSunPlugin();
};
