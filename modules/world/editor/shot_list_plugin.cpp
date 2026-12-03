/**************************************************************************/
/*  shot_list_plugin.cpp                                                  */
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

#include "shot_list_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_toaster.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "modules/terrain_deform/world_progress.h"
#include "modules/world/shot_list.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/main/viewport.h"

ShotListPlugin::ShotListPlugin() {
	toolbar = memnew(HBoxContainer);
	toolbar->hide();
	name_edit = memnew(LineEdit);
	name_edit->set_placeholder(TTRC("Shot name"));
	name_edit->set_custom_minimum_size(Size2(110, 0));
	toolbar->add_child(name_edit);
	Button *add = memnew(Button);
	add->set_text(TTRC("Add Shot"));
	add->set_tooltip_text(TTRC("Keep the editor's view as a new shot (a still) under the name on the left."));
	add->set_theme_type_variation("FlatButton");
	add->connect(SceneStringName(pressed), callable_mp(this, &ShotListPlugin::_add_shot));
	toolbar->add_child(add);
	shot_option = memnew(OptionButton);
	shot_option->set_tooltip_text(TTRC("The shot the buttons on the right act on."));
	toolbar->add_child(shot_option);
	Button *key = memnew(Button);
	key->set_text(TTRC("Add Key"));
	key->set_tooltip_text(TTRC("Keep the editor's view as the chosen shot's next key, 2 s after its last: a still becomes a clip."));
	key->set_theme_type_variation("FlatButton");
	key->connect(SceneStringName(pressed), callable_mp(this, &ShotListPlugin::_add_key));
	toolbar->add_child(key);
	Button *view = memnew(Button);
	view->set_text(TTRC("View"));
	view->set_tooltip_text(TTRC("Put the shot's camera at the shot's start (preview it through the camera)."));
	view->set_theme_type_variation("FlatButton");
	view->connect(SceneStringName(pressed), callable_mp(this, &ShotListPlugin::_view_shot));
	toolbar->add_child(view);
	render_button = memnew(Button);
	render_button->set_text(TTRC("Render"));
	render_button->set_tooltip_text(TTRC("Render the chosen shot with Movie Maker into shots/NAME/raster (saves the scene first)."));
	render_button->set_theme_type_variation("FlatButton");
	render_button->connect(SceneStringName(pressed), callable_mp(this, &ShotListPlugin::_render).bind(false));
	toolbar->add_child(render_button);
	pair_button = memnew(Button);
	pair_button->set_text(TTRC("PT Pair"));
	pair_button->set_tooltip_text(TTRC("Render the chosen shot raster and path traced (shots/NAME/raster and /pt), to compare at 100% crop."));
	pair_button->set_theme_type_variation("FlatButton");
	pair_button->connect(SceneStringName(pressed), callable_mp(this, &ShotListPlugin::_render).bind(true));
	toolbar->add_child(pair_button);
	Node3DEditor::get_singleton()->add_control_to_menu_panel(toolbar);
}

void ShotListPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("render", "list", "shot", "pair"), &ShotListPlugin::render);
	ClassDB::bind_method(D_METHOD("is_rendering"), &ShotListPlugin::is_rendering);
	ClassDB::bind_static_method("ShotListPlugin", D_METHOD("trim_render", "dir", "keep"), &ShotListPlugin::trim_render);
	ClassDB::bind_method(D_METHOD("_refresh", "select"), &ShotListPlugin::_refresh, DEFVAL(String()));
}

bool ShotListPlugin::handles(Object *p_object) const {
	return Object::cast_to<ShotList>(p_object) != nullptr;
}

void ShotListPlugin::edit(Object *p_object) {
	list = Object::cast_to<ShotList>(p_object) ? p_object->get_instance_id() : ObjectID();
	_refresh();
}

void ShotListPlugin::make_visible(bool p_visible) {
	toolbar->set_visible(p_visible);
}

ShotList *ShotListPlugin::_list() const {
	return Object::cast_to<ShotList>(ObjectDB::get_instance(list));
}

String ShotListPlugin::_chosen() const {
	return shot_option->get_selected() >= 0 ? shot_option->get_item_text(shot_option->get_selected()) : String();
}

void ShotListPlugin::_refresh(const String &p_select) {
	const String keep = p_select.is_empty() ? _chosen() : p_select;
	shot_option->clear();
	ShotList *sl = _list();
	if (!sl) {
		return;
	}
	for (const String &n : sl->get_shot_names()) {
		shot_option->add_item(n);
		if (n == keep) {
			shot_option->select(shot_option->get_item_count() - 1);
		}
	}
}

bool ShotListPlugin::_view(Transform3D &r_transform, float &r_fov) const {
	SubViewport *vp = EditorInterface::get_singleton()->get_editor_viewport_3d(0);
	Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	if (!cam) {
		return false;
	}
	r_transform = cam->get_global_transform();
	r_fov = cam->get_fov();
	return true;
}

void ShotListPlugin::_add_shot() {
	ShotList *sl = _list();
	Transform3D xf;
	float fov = 75.0f;
	if (!sl || !_view(xf, fov)) {
		return;
	}
	String name = name_edit->get_text().strip_edges().validate_node_name();
	for (int i = 1; name.is_empty() || sl->has_shot(name); i++) {
		name = vformat("shot_%d", sl->get_shot_names().size() + i);
	}
	if (!sl->get_player_node() || !sl->get_camera_node()) {
		EditorToaster::get_singleton()->popup_str(TTR("Set the shot list's player and camera first."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	// The shot's camera is a scene camera: its transform in the scene is the editor view's (both global).
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(TTR("Add Shot"), UndoRedo::MERGE_DISABLE, sl);
	ur->add_do_method(sl, "add_shot", name, xf, fov);
	ur->add_undo_method(sl, "remove_shot", name);
	ur->add_do_method(this, "_refresh", name);
	ur->add_undo_method(this, "_refresh", String());
	ur->commit_action();
	name_edit->clear();
}

void ShotListPlugin::_add_key() {
	ShotList *sl = _list();
	Transform3D xf;
	float fov = 75.0f;
	const String shot = _chosen();
	if (!sl || shot.is_empty() || !_view(xf, fov)) {
		return;
	}
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(TTR("Add Shot Key"), UndoRedo::MERGE_DISABLE, sl);
	ur->add_do_method(sl, "add_key", shot, xf, fov, 2.0f);
	ur->add_undo_method(sl, "remove_last_key", shot);
	ur->commit_action();
}

void ShotListPlugin::_view_shot() {
	ShotList *sl = _list();
	if (sl && !_chosen().is_empty()) {
		sl->seek(_chosen(), 0.0f);
	}
}

void ShotListPlugin::_render(bool p_pair) {
	ShotList *sl = _list();
	if (sl && !_chosen().is_empty()) {
		render(sl, _chosen(), p_pair);
	}
}

void ShotListPlugin::render(Object *p_list, const String &p_shot, bool p_pair) {
	ShotList *sl = Object::cast_to<ShotList>(p_list);
	ERR_FAIL_COND(!sl || !sl->has_shot(p_shot));
	ERR_FAIL_COND_MSG(is_rendering(), "A shot is rendering already.");
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	ERR_FAIL_COND_MSG(!root || root->get_scene_file_path().is_empty(), "Save the scene before rendering a shot.");
	EditorInterface::get_singleton()->save_scene(); // the render runs the scene as saved
	const String base = ProjectSettings::get_singleton()->globalize_path("res://shots").path_join(p_shot);
	for (int i = 0; i < (p_pair ? 2 : 1); i++) {
		Job j;
		j.shot = p_shot;
		j.path_traced = i == 1;
		j.dir = base.path_join(j.path_traced ? "pt" : "raster");
		j.frames = sl->get_frame_count(p_shot);
		queue.push_back(j);
	}
	expected = sl->get_warmup_frames() + sl->get_frame_count(p_shot);
	_next_job();
}

void ShotListPlugin::_next_job() {
	if (queue.is_empty()) {
		set_process(false);
		WorldProgress::set_background("shot_render", String(), 0, 0);
		render_button->set_disabled(false);
		pair_button->set_disabled(false);
		return;
	}
	current = queue[0];
	queue.remove_at(0);
	ShotList *sl = _list();
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	ERR_FAIL_NULL(root);
	// A fresh folder each time: the kept frames are the last ones written.
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->dir_exists(current.dir)) {
		Ref<DirAccess> d = DirAccess::open(current.dir);
		if (d.is_valid()) {
			d->erase_contents_recursive();
		}
	}
	da->make_dir_recursive(current.dir);
	const Vector2i res = sl ? sl->get_resolution() : Vector2i(1920, 1080);
	List<String> args;
	args.push_back("--path");
	args.push_back(ProjectSettings::get_singleton()->get_resource_path());
	args.push_back("--write-movie");
	args.push_back(current.dir.path_join("frame.png"));
	args.push_back("--fixed-fps");
	args.push_back(itos(sl ? sl->get_fps() : 24));
	args.push_back("--resolution");
	args.push_back(vformat("%dx%d", res.x, res.y));
	args.push_back(root->get_scene_file_path());
	args.push_back("--");
	args.push_back("--shot=" + current.shot);
	if (current.path_traced) {
		args.push_back("--pt");
	}
	const Error err = OS::get_singleton()->create_process(OS::get_singleton()->get_executable_path(), args, &pid);
	if (err != OK) {
		pid = 0;
		queue.clear();
		EditorToaster::get_singleton()->popup_str(TTR("Could not start the shot render."), EditorToaster::SEVERITY_ERROR);
		_next_job();
		return;
	}
	render_button->set_disabled(true);
	pair_button->set_disabled(true);
	set_process(true);
}

PackedStringArray ShotListPlugin::trim_render(const String &p_dir, int p_keep) {
	PackedStringArray frames;
	Ref<DirAccess> d = DirAccess::open(p_dir);
	if (d.is_null()) {
		return frames;
	}
	for (const String &f : d->get_files()) {
		if (f.get_extension() == "png") {
			frames.push_back(f);
		} else if (f.get_extension() == "wav") {
			d->remove(f); // Movie Maker's audio: a shot is silent
		}
	}
	frames.sort();
	PackedStringArray kept;
	for (int i = 0; i < frames.size(); i++) {
		if (i < frames.size() - p_keep) {
			d->remove(frames[i]); // the warm-up
		} else {
			kept.push_back(p_dir.path_join(frames[i]));
		}
	}
	return kept;
}

void ShotListPlugin::_finish_job() {
	const PackedStringArray kept = trim_render(current.dir, current.frames);
	print_line(vformat("ShotList: %s %s rendered, %d frame(s) in %s.", current.shot, current.path_traced ? "path traced" : "raster", kept.size(), current.dir));
	if (kept.is_empty()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Shot %s rendered no frames (see the output)."), current.shot), EditorToaster::SEVERITY_WARNING);
	}
	_next_job();
}

void ShotListPlugin::_notification(int p_what) {
	if (p_what != NOTIFICATION_PROCESS || pid == 0) {
		return;
	}
	if (OS::get_singleton()->is_process_running(pid)) {
		Ref<DirAccess> d = DirAccess::open(current.dir);
		int n = 0;
		if (d.is_valid()) {
			for (const String &f : d->get_files()) {
				n += f.get_extension() == "png";
			}
		}
		WorldProgress::set_background("shot_render", vformat(TTR("Rendering shot %s (%s)"), current.shot, current.path_traced ? TTR("path traced") : TTR("raster")), MIN(n, expected), expected);
		return;
	}
	pid = 0;
	_finish_job();
}
