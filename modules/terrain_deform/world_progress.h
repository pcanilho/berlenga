/**************************************************************************/
/*  world_progress.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                      https://berlenga.canilho.net                      */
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

// Progress for the world's long steps in the editor (docs/ideas/editor-tools.md, "Progress, never a silent freeze").
// A step that holds the main thread (TerrainGenerator3D.generate, Landscape3D.rebuild) makes a WorldProgress and steps
// it as it goes: once the step has taken half a second, Godot's progress dialog shows its name, its stage and a bar
// (as Unreal's delayed slow-task dialog and Unity's DisplayProgressBar do), redrawn at most every 0.2 s. The edited
// scene does not process meanwhile, so nothing reads a world half made; entry points that would start another long
// step (an auto Generate or rebuild) check is_busy() and wait. Nested steps show as the outer step's stage.
// Work on worker threads after the freeze shows in the editor's status bar instead (set_background).
// Outside the editor, or off the main thread, all of it does nothing.

#include "core/string/ustring.h"
#include "core/variant/callable.h"

#include <cstdint>

class WorldProgress {
	String task;
	String label;
	int steps = 0;
	int at = 0;
	uint64_t start = 0;
	bool live = false; // this one may show (the editor's main thread, not inside a deferred-call flush)
	bool shown = false;
	bool show_at_once = false;
	WorldProgress *outer = nullptr;
	int paused_mode = -1;
	String last_stage;

	void _show();

public:
	WorldProgress(const char *p_task, const String &p_label, int p_steps);
	~WorldProgress();
	WorldProgress(const WorldProgress &) = delete;
	WorldProgress &operator=(const WorldProgress &) = delete;

	// The stage now running; p_step < 0 counts one on.
	void step(const String &p_state, int p_step = -1);
	// Shows the dialog at once at p_state, for a stage known to be long that cannot step inside (one call into
	// another system's builder).
	void show_now(const String &p_state);

	// A long step is running on the main thread (its dialog's frames are being drawn).
	static bool is_busy();
	// p_callable on the next frame, outside any deferred-call flush (where the progress dialog cannot open); in a
	// game, deferred as usual.
	static void call_soon(const Callable &p_callable);
	// Background work in the editor's status bar: p_done of p_total under p_label; p_total 0 removes it. Main thread.
	static void set_background(const char *p_task, const String &p_label, int p_done, int p_total);

	// Finds silent freezes (docs/ideas/editor-tools.md, "Finding silent freezes"), as Unreal's FThreadHeartBeat hang
	// detector: with BERLENGA_FREEZE_WATCH set, a watchdog thread follows the editor's frames and reports every stall
	// of the main thread longer than half a second (drawing left out) with no progress dialog shown ("Silent editor freeze" in
	// the output). Set to a file path, it also samples the main thread's stack every 50 ms through the stall and
	// appends the samples there (addresses in the executable, for addr2line). Off when unset; Linux only for samples.
	static void start_freeze_watch();
};
