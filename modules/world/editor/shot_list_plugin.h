/**************************************************************************/
/*  shot_list_plugin.h                                                    */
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

#include "core/os/os.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class HBoxContainer;
class LineEdit;
class OptionButton;
class ShotList;

// The shot list in the 3D toolbar (docs/ideas/editor-tools.md, round 4): with a ShotList selected, "Add Shot" keeps the
// editor's view as a new shot, "Add Key" as the chosen shot's next key, "View" puts the shot's camera at its start, and
// "Render" or "PT Pair" render the shot with Movie Maker in a separate process into shots/NAME/raster (and /pt),
// keeping only the shot's own frames. The render shows in the status bar; the editor does not freeze.
class ShotListPlugin : public EditorPlugin {
	GDCLASS(ShotListPlugin, EditorPlugin);

	struct Job {
		String shot;
		bool path_traced = false;
		String dir; // absolute
		int frames = 1; // kept at the end
	};

	ObjectID list;
	HBoxContainer *toolbar = nullptr;
	LineEdit *name_edit = nullptr;
	OptionButton *shot_option = nullptr;
	Button *render_button = nullptr;
	Button *pair_button = nullptr;

	Vector<Job> queue;
	ProcessID pid = 0;
	Job current;
	int expected = 1;

	ShotList *_list() const;
	String _chosen() const;
	void _refresh(const String &p_select = String());
	bool _view(Transform3D &r_transform, float &r_fov) const;
	void _add_shot();
	void _add_key();
	void _view_shot();
	void _render(bool p_pair);
	void _next_job();
	void _finish_job();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The frames a finished render keeps: all but the last p_keep of p_dir's PNGs (and Movie Maker's WAV) removed.
	// Returns the files kept, in order.
	static PackedStringArray trim_render(const String &p_dir, int p_keep);
	bool is_rendering() const { return pid != 0 || !queue.is_empty(); }
	void render(Object *p_list, const String &p_shot, bool p_pair);

	virtual String get_plugin_name() const override { return "ShotList"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;

	ShotListPlugin();
};
