/**************************************************************************/
/*  world_mix_plugin.cpp                                                  */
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

#include "world_mix_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/slider.h"

String WorldMixEditor::placed_text(float p_target, float p_placed) {
	if (p_placed < 0.0f) {
		return vformat(TTR("%d%%, not grown"), int(Math::round(p_target * 100.0f)));
	}
	return vformat(TTR("%d%%, placed %d%%"), int(Math::round(p_target * 100.0f)), int(Math::round(p_placed * 100.0f)));
}

void WorldMixEditor::setup(Object *p_field, const Ref<Resource> &p_mix) {
	field = p_field ? p_field->get_instance_id() : ObjectID();
	mix = p_mix;
	_build();
}

void WorldMixEditor::_build() {
	for (int i = get_child_count() - 1; i >= 0; i--) {
		Node *c = get_child(i);
		remove_child(c);
		c->queue_free();
	}
	sliders.clear();
	placed.clear();
	if (mix.is_null()) {
		return;
	}
	Label *title = memnew(Label);
	title->set_text(TTR("Species mix"));
	title->set_theme_type_variation("HeaderSmall");
	add_child(title);
	const int n = mix->call("get_species_count");
	for (int i = 0; i < n; i++) {
		const Ref<Resource> sp = mix->call("get_species", i);
		String name = sp.is_valid() ? sp->get_name() : String();
		if (name.is_empty() && sp.is_valid() && !sp->get_path().is_empty()) {
			name = sp->get_path().get_file().get_basename();
		}
		if (name.is_empty()) {
			name = vformat(TTR("Species %d"), i);
		}
		HBoxContainer *row = memnew(HBoxContainer);
		add_child(row);
		Label *l = memnew(Label);
		l->set_text(name);
		l->set_custom_minimum_size(Size2(90 * EDSCALE, 0));
		l->set_clip_text(true);
		row->add_child(l);
		HSlider *s = memnew(HSlider);
		s->set_min(0.0);
		s->set_max(1.0);
		s->set_step(0.001); // as the mix stores it (a constancy class middle such as 0.505)
		s->set_value_no_signal(float(mix->call("get_frequency", i)));
		s->set_h_size_flags(SIZE_EXPAND_FILL);
		s->set_v_size_flags(SIZE_SHRINK_CENTER);
		s->connect(SceneStringName(value_changed), callable_mp(this, &WorldMixEditor::_value_changed).bind(i));
		s->connect("drag_started", callable_mp(this, &WorldMixEditor::_drag_started).bind(i));
		s->connect("drag_ended", callable_mp(this, &WorldMixEditor::_drag_ended).bind(i));
		row->add_child(s);
		Label *p = memnew(Label);
		p->set_custom_minimum_size(Size2(120 * EDSCALE, 0));
		row->add_child(p);
		// The measurement the number comes from, so a changed share reads as a departure from it.
		const String source = mix->call("get_source", i);
		if (!source.is_empty()) {
			l->set_tooltip_text(source);
			s->set_tooltip_text(source);
			p->set_tooltip_text(source);
			Label *src = memnew(Label);
			src->set_text(source);
			src->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
			src->set_modulate(Color(1, 1, 1, 0.6));
			src->set_tooltip_text(source);
			src->set_mouse_filter(MOUSE_FILTER_PASS);
			add_child(src);
		}
		sliders.push_back(s);
		placed.push_back(p);
	}
	_refresh_placed();
}

void WorldMixEditor::_refresh_placed() {
	Object *f = ObjectDB::get_instance(field);
	if (!f || mix.is_null()) {
		return;
	}
	const PackedFloat32Array got = mix->call("get_placed_frequencies", f);
	for (int i = 0; i < placed.size(); i++) {
		const float target = float(mix->call("get_frequency", i));
		placed[i]->set_text(placed_text(target, i < got.size() ? got[i] : -1.0f));
	}
}

void WorldMixEditor::_drag_started(int p_index) {
	drag_from = float(mix->call("get_frequency", p_index));
	dragging = p_index;
}

void WorldMixEditor::_value_changed(double p_value, int p_index) {
	if (mix.is_null()) {
		return;
	}
	if (dragging == p_index) {
		mix->call("set_frequency", p_index, p_value); // live: the field re-places in a thinned edit burst
		_refresh_placed();
		return;
	}
	_commit(p_index, float(mix->call("get_frequency", p_index)), float(p_value)); // a click or a key
}

void WorldMixEditor::_drag_ended(bool p_changed, int p_index) {
	dragging = -1;
	if (p_changed && mix.is_valid()) {
		_commit(p_index, drag_from, float(sliders[p_index]->get_value()));
	}
}

void WorldMixEditor::_commit(int p_index, float p_from, float p_to) {
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(TTR("Set Mix Frequency"), UndoRedo::MERGE_DISABLE, ObjectDB::get_instance(field));
	ur->add_do_method(mix.ptr(), "set_frequency", p_index, p_to);
	ur->add_undo_method(mix.ptr(), "set_frequency", p_index, p_from);
	ur->add_do_method(sliders[p_index], "set_value_no_signal", p_to);
	ur->add_undo_method(sliders[p_index], "set_value_no_signal", p_from);
	ur->commit_action();
	_refresh_placed();
}

void WorldMixEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process(true);
		} break;
		case NOTIFICATION_PROCESS: {
			// Placed shares follow the field as tiles stream and edits re-place them.
			since_refresh += get_process_delta_time();
			if (since_refresh > 0.5 && is_visible_in_tree()) {
				since_refresh = 0.0;
				_refresh_placed();
			}
		} break;
	}
}

Ref<Resource> WorldMixInspectorPlugin::field_mix(Object *p_field) {
	if (!p_field || !p_field->is_class("VegetationField3D")) {
		return Ref<Resource>();
	}
	const Ref<Resource> biome = p_field->get("biome");
	if (biome.is_null()) {
		return Ref<Resource>();
	}
	return biome->get("mix");
}

bool WorldMixInspectorPlugin::can_handle(Object *p_object) {
	return field_mix(p_object).is_valid();
}

void WorldMixInspectorPlugin::parse_begin(Object *p_object) {
	WorldMixEditor *ed = memnew(WorldMixEditor);
	ed->setup(p_object, field_mix(p_object));
	add_custom_control(ed);
}

void WorldMixPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			inspector.instantiate();
			add_inspector_plugin(inspector);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_inspector_plugin(inspector);
			inspector.unref();
		} break;
	}
}
