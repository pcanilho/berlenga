/**************************************************************************/
/*  world_map_plugin.h                                                    */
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
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class ImageTexture;
class Label;
class TerrainGenerator3D;

// The whole world seen from above (docs/ideas/editor-tools.md, round 4), as Unreal's World Partition 2D grid and
// Gaea's 2D view: the generator's grid as layers (relief, rivers, water, geology, sediment), the plant fields' biome
// maps, the map Paint Mask is painting (live), and the 3D camera. Wheel zooms, the middle button pans, a double click
// moves the 3D view there. With Paint Mask on, strokes here paint the same map through the same code and undo.
class WorldMapView : public Control {
	GDCLASS(WorldMapView, Control);

public:
	enum Layer {
		LAYER_RELIEF = 1,
		LAYER_RIVERS = 2,
		LAYER_WATER = 4,
		LAYER_GEOLOGY = 8,
		LAYER_SEDIMENT = 16,
		LAYER_BIOME = 32,
		LAYER_MASK = 64,
	};

private:
	uint32_t layers = LAYER_RELIEF | LAYER_RIVERS | LAYER_WATER | LAYER_BIOME | LAYER_MASK;
	ObjectID generator;
	Ref<ImageTexture> base; // the generator's layers composed
	Rect2 base_rect;
	Vector2 centre; // world x, z at the view's middle
	float scale = 0.0f; // pixels per metre; 0: fit on the next draw
	bool panning = false;
	Vector2 hover = Vector2(Math::NaN, Math::NaN); // world x, z under the cursor
	bool stale = true;

	Vector2 _to_screen(const Vector2 &p_world) const;
	Vector2 _to_world(const Vector2 &p_screen) const;
	Rect2 _screen_rect(const Rect2 &p_world) const;
	void _jump(const Vector2 &p_world);
	void _generated();

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

public:
	// The generator's grid as one image (RGBA8, one pixel a cell) with p_layers drawn: hillshaded relief tinted by
	// height, water and rivers over it, geology or sediment tints. Static for the tests.
	static Ref<Image> compose(const TerrainGenerator3D *p_generator, uint32_t p_layers);

	void set_layer(uint32_t p_layer, bool p_on);
	uint32_t get_layers() const { return layers; }
	void rebuild(); // recompose from the edited scene's generator (under a progress dialog when slow)
	void fit();
	void show_panel(); // brings the World Map panel up (the tests open it so)
	Rect2 get_base_rect() const { return base_rect; }
	Vector2 world_to_view(const Vector2 &p_world) const { return _to_screen(p_world); }

	WorldMapView();
};

class WorldMapPlugin : public EditorPlugin {
	GDCLASS(WorldMapPlugin, EditorPlugin);

	VBoxContainer *panel = nullptr;
	WorldMapView *view = nullptr;
	Label *status = nullptr;
	Button *panel_button = nullptr;

	void _layer_toggled(bool p_on, uint32_t p_layer);
	void _build_panel();

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "WorldMap"; }
	WorldMapView *get_view() const { return view; }

	WorldMapPlugin();
};
