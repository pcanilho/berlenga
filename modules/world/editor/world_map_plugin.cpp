/**************************************************************************/
/*  world_map_plugin.cpp                                                  */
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

#include "world_map_plugin.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_bottom_panel.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_viewport.h"
#include "editor/themes/editor_scale.h"
#include "modules/terrain_deform/terrain_generator_3d.h"
#include "modules/terrain_deform/world_progress.h"
#include "modules/world/editor/world_mask_paint_plugin.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/main/viewport.h"
#include "scene/resources/image_texture.h"

/* Composing the generator's layers */

static Color _lerp3(const Color &p_a, const Color &p_b, const Color &p_c, float p_t) {
	return p_t < 0.5f ? p_a.lerp(p_b, p_t * 2.0f) : p_b.lerp(p_c, p_t * 2.0f - 1.0f);
}

Ref<Image> WorldMapView::compose(const TerrainGenerator3D *p_generator, uint32_t p_layers) {
	ERR_FAIL_COND_V(!p_generator || !p_generator->has_result(), Ref<Image>());
	const Vector2i n = p_generator->get_grid_size();
	const Rect2 rect = p_generator->get_result_rect();
	const Ref<Image> hi = p_generator->get_height_image();
	ERR_FAIL_COND_V(hi.is_null() || hi->get_width() != n.x || hi->get_height() != n.y, Ref<Image>());
	const float *h = reinterpret_cast<const float *>(hi->ptr());
	const Ref<Image> water = (p_layers & LAYER_WATER) ? p_generator->get_water_image() : Ref<Image>();
	const Ref<Image> drain = (p_layers & LAYER_RIVERS) ? p_generator->get_drainage_image() : Ref<Image>();
	const Ref<Image> geo = (p_layers & LAYER_GEOLOGY) ? p_generator->get_geology_image() : Ref<Image>();
	const Ref<Image> sed = (p_layers & LAYER_SEDIMENT) ? p_generator->get_sediment_image() : Ref<Image>();
	auto grid = [&](const Ref<Image> &p_img, int p_stride) -> const float * {
		return p_img.is_valid() && p_img->get_width() == n.x && p_img->get_height() == n.y && p_img->get_data().size() >= int64_t(n.x) * n.y * p_stride * 4 ? reinterpret_cast<const float *>(p_img->ptr()) : nullptr;
	};
	const float *wd = grid(water, 1);
	const float *dr = grid(drain, 1);
	const float *gl = grid(geo, 4);
	const float *sd = grid(sed, 1);
	float lo = Math::INF;
	float top = -Math::INF;
	for (int i = 0; i < n.x * n.y; i++) {
		if (Math::is_finite(h[i])) {
			lo = MIN(lo, h[i]);
			top = MAX(top, h[i]);
		}
	}
	const float span = MAX(top - lo, 1.0f);
	const float cell = rect.size.x / MAX(n.x - 1, 1);
	const float river_area = MAX(float(p_generator->get_water_river_min_area()), 1.0f);
	const Vector3 sun = Vector3(-1.0f, 1.4f, -1.0f).normalized(); // from the north-west, as maps are shaded
	Ref<Image> out = Image::create_empty(n.x, n.y, false, Image::FORMAT_RGBA8);
	uint8_t *w = out->ptrw();
	for (int z = 0; z < n.y; z++) {
		for (int x = 0; x < n.x; x++) {
			const int i = z * n.x + x;
			auto at = [&](int p_x, int p_z) {
				const float v = h[CLAMP(p_z, 0, n.y - 1) * n.x + CLAMP(p_x, 0, n.x - 1)];
				return Math::is_finite(v) ? v : h[i];
			};
			const float dx = (at(x + 1, z) - at(x - 1, z)) / (2.0f * cell);
			const float dz = (at(x, z + 1) - at(x, z - 1)) / (2.0f * cell);
			const float shade = CLAMP(Vector3(-dx, 1.0f, -dz).normalized().dot(sun), 0.0f, 1.0f) * 0.75f + 0.25f;
			Color c(0.55f, 0.55f, 0.55f);
			if (p_layers & LAYER_RELIEF) {
				c = _lerp3(Color(0.33f, 0.47f, 0.28f), Color(0.62f, 0.56f, 0.42f), Color(0.9f, 0.9f, 0.9f), CLAMP((h[i] - lo) / span, 0.0f, 1.0f));
			}
			if (gl) {
				// Soil (brown) by its depth, rock and scree (greys), sand (pale) where the soil channel is negative.
				const float soil = gl[i * 4 + 0];
				const float rock = CLAMP(gl[i * 4 + 1], 0.0f, 1.0f);
				const float talus = CLAMP(Math::abs(gl[i * 4 + 2]), 0.0f, 1.0f);
				Color g = soil < 0.0f ? Color(0.86f, 0.79f, 0.56f) : Color(0.36f, 0.6f, 0.25f).lerp(Color(0.45f, 0.32f, 0.18f), CLAMP(soil, 0.0f, 1.0f));
				g = g.lerp(Color(0.72f, 0.71f, 0.68f), talus).lerp(Color(0.45f, 0.45f, 0.47f), rock);
				c = c.lerp(g, 0.7f);
			}
			if (sd) {
				c = c.lerp(Color(0.6f, 0.42f, 0.2f), CLAMP(sd[i] / 5.0f, 0.0f, 0.7f));
			}
			c *= shade;
			if (wd && wd[i] > 0.05f) {
				c = c.lerp(Color(0.12f, 0.3f, 0.55f), CLAMP(0.55f + wd[i] / 20.0f, 0.0f, 0.92f));
			}
			if (dr && dr[i] >= river_area) {
				c = c.lerp(Color(0.2f, 0.47f, 0.9f), CLAMP(0.6f + 0.2f * (Math::log(dr[i] / river_area) / 2.302585093f), 0.0f, 1.0f));
			}
			uint8_t *o = w + i * 4;
			o[0] = uint8_t(CLAMP(c.r, 0.0f, 1.0f) * 255.0f);
			o[1] = uint8_t(CLAMP(c.g, 0.0f, 1.0f) * 255.0f);
			o[2] = uint8_t(CLAMP(c.b, 0.0f, 1.0f) * 255.0f);
			o[3] = 255;
		}
	}
	return out;
}

/* The view */

WorldMapView::WorldMapView() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_custom_minimum_size(Size2(0, 260 * EDSCALE));
	set_v_size_flags(SIZE_EXPAND_FILL);
}

static TerrainGenerator3D *_find_generator() {
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	if (!root) {
		return nullptr;
	}
	TerrainGenerator3D *g = Object::cast_to<TerrainGenerator3D>(root);
	if (g) {
		return g;
	}
	TypedArray<Node> found = root->find_children("*", "TerrainGenerator3D", true, false);
	return found.is_empty() ? nullptr : Object::cast_to<TerrainGenerator3D>(found[0]);
}

void WorldMapView::set_layer(uint32_t p_layer, bool p_on) {
	layers = p_on ? (layers | p_layer) : (layers & ~p_layer);
	if (p_layer & (LAYER_RELIEF | LAYER_RIVERS | LAYER_WATER | LAYER_GEOLOGY | LAYER_SEDIMENT)) {
		rebuild();
	}
	queue_redraw();
}

void WorldMapView::_generated() {
	stale = true;
	if (is_visible_in_tree()) {
		WorldProgress::call_soon(callable_mp(this, &WorldMapView::rebuild));
	}
}

void WorldMapView::rebuild() {
	stale = false;
	TerrainGenerator3D *g = _find_generator();
	const ObjectID id = g ? g->get_instance_id() : ObjectID();
	if (id != generator) {
		if (TerrainGenerator3D *old = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(generator))) {
			old->disconnect("generated", callable_mp(this, &WorldMapView::_generated));
		}
		generator = id;
		if (g) {
			g->connect("generated", callable_mp(this, &WorldMapView::_generated));
		}
		scale = 0.0f; // a new world: fit it
	}
	if (!g || !g->has_result()) {
		base.unref();
		base_rect = Rect2();
		queue_redraw();
		return;
	}
	// A 44 km world's grid is millions of cells: past half a second, say so.
	WorldProgress progress("world_map", TTR("World Map"), 1);
	progress.step(TTR("Composing the map layers"));
	const Ref<Image> img = compose(g, layers);
	base_rect = g->get_result_rect();
	if (img.is_valid()) {
		if (base.is_valid() && base->get_size() == Size2(img->get_size())) {
			base->update(img);
		} else {
			base = ImageTexture::create_from_image(img);
		}
	}
	queue_redraw();
}

void WorldMapView::_bind_methods() {
	ClassDB::bind_method(D_METHOD("rebuild"), &WorldMapView::rebuild);
	ClassDB::bind_method(D_METHOD("fit"), &WorldMapView::fit);
	ClassDB::bind_method(D_METHOD("show_panel"), &WorldMapView::show_panel);
	ClassDB::bind_method(D_METHOD("get_base_rect"), &WorldMapView::get_base_rect);
	ClassDB::bind_method(D_METHOD("set_layer", "layer", "on"), &WorldMapView::set_layer);
}

void WorldMapView::show_panel() {
	EditorNode::get_bottom_panel()->make_item_visible(Object::cast_to<Control>(get_parent()));
}

void WorldMapView::fit() {
	Rect2 r = base_rect;
	if (!r.has_area()) {
		if (WorldMaskPaintPlugin *p = WorldMaskPaintPlugin::get_singleton()) {
			r = p->get_paint_rect();
		}
	}
	if (!r.has_area() || get_size().x <= 0.0f) {
		scale = 0.0f;
		return;
	}
	centre = r.get_center();
	scale = MIN(get_size().x / r.size.x, get_size().y / r.size.y) * 0.95f;
	queue_redraw();
}

Vector2 WorldMapView::_to_screen(const Vector2 &p_world) const {
	return (p_world - centre) * scale + get_size() * 0.5f;
}

Vector2 WorldMapView::_to_world(const Vector2 &p_screen) const {
	return (p_screen - get_size() * 0.5f) / MAX(scale, 1e-6f) + centre;
}

Rect2 WorldMapView::_screen_rect(const Rect2 &p_world) const {
	return Rect2(_to_screen(p_world.position), p_world.size * scale);
}

// Moves the 3D view's pivot to p_world on the ground, keeping its angle and distance.
void WorldMapView::_jump(const Vector2 &p_world) {
	Node3DEditorViewport *vp = Node3DEditor::get_singleton()->get_editor_viewport(0);
	if (!vp) {
		return;
	}
	TerrainGenerator3D *g = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(generator));
	const Vector3 p(p_world.x, 0.0f, p_world.y);
	const float y = g && g->has_result() ? float(g->get_height(p)) : WorldMaskPaintPlugin::ground_height(nullptr, p);
	Dictionary st = vp->get_state();
	st["position"] = Vector3(p_world.x, Math::is_finite(y) ? y : 0.0f, p_world.y);
	vp->set_state(st);
}

void WorldMapView::gui_input(const Ref<InputEvent> &p_event) {
	WorldMaskPaintPlugin *painter = WorldMaskPaintPlugin::get_singleton();
	const bool painting = painter && painter->is_painting() && (layers & LAYER_MASK);
	const Ref<InputEventMouseButton> mb = p_event;
	const Ref<InputEventMouseMotion> mm = p_event;
	if (mb.is_valid() && mb->is_pressed() && (mb->get_button_index() == MouseButton::WHEEL_UP || mb->get_button_index() == MouseButton::WHEEL_DOWN)) {
		const Vector2 keep = _to_world(mb->get_position());
		scale *= mb->get_button_index() == MouseButton::WHEEL_UP ? 1.25f : 0.8f;
		scale = CLAMP(scale, 1e-5f, 64.0f);
		centre += keep - _to_world(mb->get_position()); // zoom about the cursor
		queue_redraw();
		accept_event();
		return;
	}
	if (mb.is_valid() && mb->get_button_index() == MouseButton::MIDDLE) {
		panning = mb->is_pressed();
		accept_event();
		return;
	}
	if (mm.is_valid()) {
		hover = _to_world(mm->get_position());
		if (panning) {
			centre -= mm->get_relative() / MAX(scale, 1e-6f);
		}
		queue_redraw();
	}
	if (mb.is_valid() && mb->is_pressed()) {
		grab_focus();
	}
	if (painting) {
		Vector3 hit;
		bool has_hit = false;
		const Ref<InputEventMouse> m = p_event;
		if (m.is_valid()) {
			const Vector2 w = _to_world(m->get_position());
			hit = Vector3(w.x, 0.0f, w.y);
			hit.y = WorldMaskPaintPlugin::ground_height(painter->get_painted_node(), hit);
			has_hit = painter->get_paint_rect().grow(painter->get_brush_radius()).has_point(w);
		}
		if (painter->paint_event(p_event, has_hit, hit)) {
			queue_redraw();
			accept_event();
			return;
		}
	}
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT && mb->is_double_click()) {
		_jump(_to_world(mb->get_position()));
		accept_event();
	}
}

void WorldMapView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			set_process(is_visible_in_tree());
			if (is_visible_in_tree() && (stale || !base.is_valid())) {
				WorldProgress::call_soon(callable_mp(this, &WorldMapView::rebuild));
			}
		} break;
		case NOTIFICATION_PROCESS: {
			queue_redraw(); // the 3D camera and the live strokes move
			// Ground that arrived since (a scene opened before its generator finished, a generator added): compose it.
			if (!base.is_valid() && Engine::get_singleton()->get_process_frames() % 30 == 0) {
				TerrainGenerator3D *g = _find_generator();
				if (g && g->has_result() && !WorldProgress::is_busy()) {
					rebuild();
				}
			}
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			hover = Vector2(Math::NaN, Math::NaN);
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			if (scale <= 0.0f) {
				fit();
			}
			draw_rect(Rect2(Vector2(), get_size()), Color(0.1f, 0.11f, 0.13f));
			if (base.is_valid()) {
				draw_texture_rect(base, _screen_rect(base_rect));
			}
			Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
			if ((layers & LAYER_BIOME) && root) {
				for (const Variant &v : root->find_children("*", "VegetationField3D", true, false)) {
					Node *f = Object::cast_to<Node>(v);
					const Ref<Texture2D> map = f ? f->get("biome_map") : Variant();
					const Rect2 r = f ? Rect2(f->get("biome_map_rect")) : Rect2();
					if (map.is_valid() && r.has_area()) {
						draw_texture_rect(map, _screen_rect(r), false, Color(1, 1, 1, 0.45f));
					}
				}
			}
			WorldMaskPaintPlugin *painter = WorldMaskPaintPlugin::get_singleton();
			const bool painting = painter && painter->is_painting() && (layers & LAYER_MASK);
			if (painting && painter->get_overlay_texture().is_valid()) {
				draw_texture_rect(painter->get_overlay_texture(), _screen_rect(painter->get_paint_rect()));
				draw_rect(_screen_rect(painter->get_paint_rect()), Color(1.0f, 0.6f, 0.2f, 0.8f), false, 1.0f);
			}
			// The 3D camera: a dot and its heading.
			SubViewport *vp = EditorInterface::get_singleton()->get_editor_viewport_3d(0);
			Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
			if (cam) {
				const Vector3 p = cam->get_global_position();
				const Vector3 f = -cam->get_global_transform().basis.get_column(2);
				const Vector2 s = _to_screen(Vector2(p.x, p.z));
				Vector2 d(f.x, f.z);
				d = d.length() > 1e-4f ? d.normalized() : Vector2(0, -1);
				draw_line(s, s + d * 24.0f * EDSCALE, Color(1, 1, 1), 2.0f);
				draw_circle(s, 4.0f * EDSCALE, Color(1.0f, 0.85f, 0.2f));
			}
			if (painting && hover.is_finite()) {
				draw_arc(_to_screen(hover), painter->get_brush_radius() * scale, 0.0f, Math::TAU, 48, Color(1, 1, 1, 0.9f), 1.0f);
			}
			if (!base.is_valid() && !painting) {
				const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
				draw_string(font, Vector2(12, 24) * EDSCALE, TTR("No generated ground in this scene (a TerrainGenerator3D with a result)."), HORIZONTAL_ALIGNMENT_LEFT, -1, get_theme_font_size(SceneStringName(font_size), SNAME("Label")), Color(1, 1, 1, 0.7f));
			}
		} break;
	}
}

/* The panel */

WorldMapPlugin::WorldMapPlugin() {
	_build_panel();
}

void WorldMapPlugin::_build_panel() {
	panel = memnew(VBoxContainer);
	panel->set_name(TTRC("World Map"));
	HBoxContainer *bar = memnew(HBoxContainer);
	panel->add_child(bar);
	view = memnew(WorldMapView);
	const struct {
		const char *name;
		uint32_t layer;
	} toggles[] = {
		{ TTRC("Relief"), WorldMapView::LAYER_RELIEF },
		{ TTRC("Rivers"), WorldMapView::LAYER_RIVERS },
		{ TTRC("Water"), WorldMapView::LAYER_WATER },
		{ TTRC("Geology"), WorldMapView::LAYER_GEOLOGY },
		{ TTRC("Sediment"), WorldMapView::LAYER_SEDIMENT },
		{ TTRC("Biome"), WorldMapView::LAYER_BIOME },
		{ TTRC("Painted Map"), WorldMapView::LAYER_MASK },
	};
	for (const auto &t : toggles) {
		CheckBox *cb = memnew(CheckBox);
		cb->set_text(t.name);
		cb->set_pressed_no_signal(view->get_layers() & t.layer);
		cb->connect(SceneStringName(toggled), callable_mp(this, &WorldMapPlugin::_layer_toggled).bind(t.layer));
		bar->add_child(cb);
	}
	Button *fit = memnew(Button);
	fit->set_text(TTRC("Fit"));
	fit->set_tooltip_text(TTRC("Show the whole world."));
	fit->connect(SceneStringName(pressed), callable_mp(view, &WorldMapView::fit));
	bar->add_child(fit);
	Button *refresh = memnew(Button);
	refresh->set_text(TTRC("Refresh"));
	refresh->set_tooltip_text(TTRC("Compose the map again from the generator (it also does after each Generate)."));
	refresh->connect(SceneStringName(pressed), callable_mp(view, &WorldMapView::rebuild));
	bar->add_child(refresh);
	status = memnew(Label);
	status->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	status->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	status->set_text(TTRC("Wheel: zoom. Middle drag: pan. Double-click: move the 3D view there. With Paint Mask on, paint here."));
	status->set_modulate(Color(1, 1, 1, 0.6f));
	status->set_clip_text(true);
	bar->add_child(status);
	panel->add_child(view);
}

void WorldMapPlugin::_layer_toggled(bool p_on, uint32_t p_layer) {
	view->set_layer(p_layer, p_on);
}

void WorldMapPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (panel == nullptr) {
				_build_panel();
			}
			panel_button = add_control_to_bottom_panel(panel, TTR("World Map"));
		} break;
		case NOTIFICATION_EXIT_TREE: {
			// Out of the bottom panel the panel belongs to no tree, so it is freed here (EditorPlugin's documented
			// contract for remove_control_from_bottom_panel). Left alive it outlived the editor: its controls' canvas
			// items and theme resources leaked at exit, and the RIDs were released after their servers.
			remove_control_from_bottom_panel(panel);
			memdelete(panel);
			panel = nullptr;
			view = nullptr;
			status = nullptr;
			panel_button = nullptr;
		} break;
	}
}
