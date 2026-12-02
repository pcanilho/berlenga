/**************************************************************************/
/*  world_mix_plugin.h                                                    */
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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class HSlider;
class Label;

// A plant field's species mix in its inspector (docs/ideas/editor-tools.md, J): each species of the biome's mix
// (Biome.mix, a SpeciesMix) with its measured frequency as a slider, how often the field has placed it beside that, and
// where the number comes from. A slider drag re-places the plants as it moves (the field's edit burst) and is one undo
// step.
class WorldMixEditor : public VBoxContainer {
	GDCLASS(WorldMixEditor, VBoxContainer);

	ObjectID field;
	Ref<Resource> mix;
	Vector<HSlider *> sliders;
	Vector<Label *> placed;
	float drag_from = 0.0f;
	int dragging = -1; // the slider being dragged
	double since_refresh = 0.0;

	void _build();
	void _refresh_placed();
	void _value_changed(double p_value, int p_index);
	void _drag_started(int p_index);
	void _drag_ended(bool p_changed, int p_index);
	void _commit(int p_index, float p_from, float p_to);

protected:
	void _notification(int p_what);

public:
	// Shares for a label: the target and the placed share in percent, or that the field does not grow it.
	static String placed_text(float p_target, float p_placed);
	void setup(Object *p_field, const Ref<Resource> &p_mix);
};

class WorldMixInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(WorldMixInspectorPlugin, EditorInspectorPlugin);

public:
	// The mix a field grows: its biome's, if it has one.
	static Ref<Resource> field_mix(Object *p_field);
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};

class WorldMixPlugin : public EditorPlugin {
	GDCLASS(WorldMixPlugin, EditorPlugin);

	Ref<WorldMixInspectorPlugin> inspector;

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "WorldMix"; }
};
