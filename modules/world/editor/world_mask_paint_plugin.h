/**************************************************************************/
/*  world_mask_paint_plugin.h                                             */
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
#include "scene/3d/decal.h"
#include "scene/resources/image_texture.h"

class Button;
class HBoxContainer;
class OptionButton;
class SpinBox;

// Paints the world systems' mask maps in the 3D viewport (docs/ideas/editor-tools.md, B), after Terrain3D's paint
// tools and Unreal's landscape layer painting: select a node with a mask slot (VegetationField3D.density_mask,
// TerrainGenerator3D.uplift_map / sea_map, GroundSurface3D.type_map / mud_map, WeatherMap3D.painted_map and any
// other "<name>_map" or "<name>_mask" with a "<name>_rect", or a node with get_world_rect()), toggle "Paint Mask",
// pick the slot and channel, and paint on the ground. LMB applies the operation; Ctrl reverses it (add and subtract
// swap, replace paints the inverse value), Shift smooths, Alt+LMB picks the value under the cursor, [ and ] size the
// brush, and Esc or RMB drops the stroke under way (Terrain3D's and Unreal's landscape keys, editor-tools.md H).
// Fields that refresh part of themselves (notify_<slot>_changed) take the paint live while the stroke is dragged, at
// a thinned preview density until it stops. A decal shows the channel while painting. Each stroke is one undo step holding only the pixels it
// touched (Terrain3D's backup_region). A slot with no map gets one over its rect at the chosen texel size; a map of
// a saved scene is saved next to it as a resource when the scene is saved.
class WorldMaskPaintPlugin : public EditorPlugin {
	GDCLASS(WorldMaskPaintPlugin, EditorPlugin);

public:
	enum Operation {
		OP_ADD,
		OP_SUBTRACT,
		OP_REPLACE,
		OP_SMOOTH,
	};

	struct Slot {
		StringName property;
		bool image = false; // an Image property, else a Texture2D
		StringName rect_property; // empty: the node's get_world_rect()
		float fill = 0.0f; // the value a new map starts at
		bool height = false; // a height map in metres (FORMAT_RF, TerrainSculptLayer3D), else 0..1 channels (RGBA8)
	};

	// The mask slots p_node offers, in property order.
	static Vector<Slot> find_slots(const Object *p_node);
	// The world rect of a slot on p_node (x, z); empty when it has none.
	static Rect2 slot_rect(const Object *p_node, const Slot &p_slot);
	// Applies one dab of p_operation to p_image (RGBA8 on p_channel, or RF in metres), centred at pixel p_center with radius p_radius
	// pixels; returns the pixel rect it changed (empty when none). Shared with the tests.
	static Rect2i apply_dab(const Ref<Image> &p_image, int p_channel, Operation p_operation, const Vector2 &p_center, float p_radius, float p_strength, float p_value);

private:
	static WorldMaskPaintPlugin *singleton;
	Node3D *node = nullptr;
	Vector<Slot> slots;
	HBoxContainer *toolbar = nullptr;
	Button *paint_button = nullptr;
	OptionButton *slot_option = nullptr;
	OptionButton *channel_option = nullptr;
	OptionButton *operation_option = nullptr;
	SpinBox *value_spin = nullptr;
	SpinBox *radius_spin = nullptr;
	SpinBox *strength_spin = nullptr;
	SpinBox *texel_spin = nullptr;

	Ref<Image> image; // the slot's map being painted, RGBA8
	Rect2 rect; // its world rect
	Ref<ImageTexture> overlay_texture;
	Ref<Image> overlay_image;
	Decal *overlay = nullptr;
	bool stroking = false;
	Ref<Image> stroke_before; // the map at the stroke's start
	Rect2i stroke_rect; // the pixels the stroke changed
	Rect2i live_rect; // the pixels changed since the stroke's last live store
	uint64_t live_usec = 0; // when the stroke last stored live
	bool live_stored = false; // the stroke handed the node part of itself already
	HashSet<ObjectID> dirty_textures; // painted textures to save with their scenes

	void _paint_toggled(bool p_on);
	void _slot_selected(int p_index);
	void _update_slots();
	bool _prepare();
	void _update_overlay(const Rect2i &p_rect);
	void _clear_overlay();
	void _fill();
	bool _ground_hit(Camera3D *p_camera, const Vector2 &p_screen, Vector3 &r_hit) const { return ground_hit(node, p_camera, p_screen, r_hit); }
	float _ground_height(const Vector3 &p_position) const { return ground_height(node, p_position); }
	void _dab(const Vector3 &p_world, Operation p_operation, bool p_inverse);
	bool _live_slot() const;
	void _live_store(bool p_now);
	void _cancel_stroke();
	bool _pick(const Vector3 &p_world);
	void _commit(const String &p_action);
	void _store(const Ref<Image> &p_image, const Rect2i &p_pixels);
	void _notify_users(const Ref<Texture2D> &p_texture, const Rect2 &p_area);

protected:
	static void _bind_methods();
	void _undo_blit(Object *p_node, const StringName &p_property, const Ref<Image> &p_part, const Vector2i &p_at);

public:
	// The ground under p_position: the highest generated terrain in the edited scene, else the first collider below,
	// else p_near's height. Shared with the other world tools (Place Setup's drop).
	static float ground_height(Node3D *p_near, const Vector3 &p_position);
	// Where the view ray under p_screen meets that ground.
	static bool ground_hit(Node3D *p_near, Camera3D *p_camera, const Vector2 &p_screen, Vector3 &r_hit);

	virtual String get_plugin_name() const override { return "WorldMaskPaint"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;
	virtual void save_external_data() override;

	// The painter, for the other views that paint through it (the World Map panel).
	static WorldMaskPaintPlugin *get_singleton() { return singleton; }
	// Paint Mask is on with a map open.
	bool is_painting() const;
	// One input event of a stroke, with the ground point under the cursor (p_has_hit false off the ground): the 3D
	// view and the World Map both paint through it, so keys, undo and live stores are the same. True when used.
	bool paint_event(const Ref<InputEvent> &p_event, bool p_has_hit, const Vector3 &p_hit);
	// The map being painted, as the 3D view's overlay shows it, and its world rect (x, z).
	Ref<Texture2D> get_overlay_texture() const { return overlay_texture; }
	Rect2 get_paint_rect() const { return rect; }
	float get_brush_radius() const;
	Node3D *get_painted_node() const { return node; }

	WorldMaskPaintPlugin();
	~WorldMaskPaintPlugin();
};

VARIANT_ENUM_CAST(WorldMaskPaintPlugin::Operation);
