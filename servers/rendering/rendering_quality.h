/**************************************************************************/
/*  rendering_quality.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/type_info.h"
#include "core/variant/variant.h"

#include <atomic>

// One quality ladder for the whole engine (docs/ideas/quality-and-budgets.md), after Unreal Engine's
// scalability groups (sg.TextureQuality, sg.ShadowQuality, ...): an overall level sets every group, a group
// may then be moved alone, and each group level is a table of existing project settings. A feature says how
// it scales by registering its rows; a game's options menu maps onto the overall level and the groups.
//
// High is every setting as the project has it (the default level, so a project that never touches the ladder
// renders as before); Ultra goes above that (full meshes at every distance, no texture cap); Medium and Low
// trade detail for speed and memory. Rows only write settings the renderer reads at run time.
class RenderingQuality : public Object {
	GDCLASS(RenderingQuality, Object);

public:
	enum Level {
		LEVEL_LOW,
		LEVEL_MEDIUM,
		LEVEL_HIGH,
		LEVEL_ULTRA,
		LEVEL_MAX,
	};

	enum Group {
		GROUP_TEXTURES,
		GROUP_GEOMETRY,
		GROUP_SHADOWS,
		GROUP_PATH_TRACING,
		GROUP_REFLECTIONS,
		GROUP_VOLUMETRICS,
		GROUP_VEGETATION,
		GROUP_EFFECTS,
		GROUP_POST_PROCESS,
		GROUP_MAX,
	};

	// Who chose the levels in force: the project's settings, the player by hand (set_level, set_group_level), or
	// the first-run benchmark (QualityBenchmark, apply_auto_level). A hand choice is never overridden.
	enum Source {
		SOURCE_PROJECT,
		SOURCE_USER,
		SOURCE_AUTO,
	};

private:
	static RenderingQuality *singleton;

	struct Row {
		Group group = GROUP_TEXTURES;
		String setting;
		Variant values[LEVEL_MAX]; // NIL: the project's own value at that level.
	};
	LocalVector<Row> rows;
	HashMap<String, Variant> project_values; // Each row's setting as the project had it, before the ladder wrote it.

	Level level = LEVEL_HIGH;
	int group_levels[GROUP_MAX]; // -1: follows the overall level.
	bool applying = false;
	bool set_by_call = false; // A script set a level before the startup apply: keep it.
	// rendering/quality/* as last read: only a change to these (not the rows the ladder writes, nor a level
	// chosen by a script) re-applies the project's levels.
	int seen_level = -2;
	int seen_group_levels[GROUP_MAX];
	bool _read_project_levels(int &r_level, int *r_groups) const;

	// The choice kept in user://rendering_quality.cfg (rendering/quality/remember_choice): source, levels, the
	// video adapter an automatic pick was measured on and its frame times.
	Source source = SOURCE_PROJECT;
	String auto_adapter;
	Dictionary auto_results;
	bool _can_remember() const;
	void _save_choice();
	void _load_choice(bool p_apply);
	static String _adapter_id();
	void _apply_levels(Level p_level, const int *p_groups);

	void _register_engine_rows();
	void _register_phone_rows();
	void _apply_group(Group p_group);
	void _apply_group_at(Group p_group, Level p_level);
	bool transient = false; // apply_level_transient() in force.
	void _push_startup_settings(Group p_group);
	void _on_settings_changed();
	void _startup();

	// Thermal steps (docs/ideas/mobile-thermal-scaling.md, rendering/quality/thermal/*): 0 cool, 1-2 cap dynamic
	// resolution's largest scale, 3-4 lower the frame rate cap (and, with thermal/quality_drop, the levels).
	int thermal_step = 0;
	uint64_t thermal_last_eval_msec = 0;
	uint64_t thermal_lower_since_msec = 0; // when the wanted step first fell below the one in force (0: it has not)
	int thermal_quality_offset = 0; // levels taken off every group while hot (never saved as a choice)
	int thermal_saved_max_fps = -1; // Engine.max_fps before a frame rate step (-1: no step in force)
	std::atomic<float> thermal_max_scale{ 1.0f };
	std::atomic<float> thermal_fps_cap{ 0.0f };
	int _thermal_wanted_step(int &r_state, float &r_headroom) const;
	void _set_thermal_step(int p_step, int p_state, float p_headroom);

protected:
	static void _bind_methods();

public:
	static RenderingQuality *get_singleton() { return singleton; }

	static const char *get_group_name(Group p_group);

	// The player's choice (an options menu): remembered, and never overridden by an automatic pick.
	void set_level(Level p_level);
	Level get_level() const { return level; }

	Source get_level_source() const { return source; }
	// True on a first run (nothing chosen yet), and after an automatic pick when the video adapter changed;
	// never after a hand choice. rendering/quality/auto_detect off: always false.
	bool needs_auto_detect() const;
	// An automatic pick (QualityBenchmark): applied and remembered unless the player chose by hand (returns false).
	bool apply_auto_level(Level p_level, const Dictionary &p_results);
	Dictionary get_auto_results() const { return auto_results; }
	// Forgets the remembered choice, by hand or automatic (an "Auto" entry in an options menu): the levels in force
	// stay until the next pick, and needs_auto_detect() is true.
	void forget_choice();
	// For measuring (QualityBenchmark): applies p_level to every group, neither as a choice nor remembered.
	void apply_level_transient(Level p_level);
	// Puts back the levels that were chosen (after apply_level_transient).
	void restore_chosen_levels();

	// p_level -1: the group follows the overall level again.
	void set_group_level(Group p_group, int p_level);
	int get_group_level(Group p_group) const;
	Level get_effective_group_level(Group p_group) const;

	// A setting that scales with p_group: p_values holds one value per level, Low to Ultra; null keeps the
	// project's own value at that level. Re-registering a setting replaces its row.
	void register_setting(Group p_group, const String &p_setting, const Array &p_values);
	void unregister_setting(const String &p_setting);
	Dictionary get_group_settings(Group p_group, Level p_level) const;

	// Reads rendering/quality/level and rendering/quality/groups/* and applies them (startup, and when the
	// project settings change).
	void apply_project_settings();

	// Once a frame from the main loop: follows the device's heat when rendering/quality/thermal/enabled is on.
	void update_thermal();
	int get_thermal_step() const { return thermal_step; }
	// Read by the renderer (any thread): dynamic resolution's largest scale (1 when cool), and the frame rate the
	// frame is capped to while hot (0: none).
	float get_thermal_max_scale() const { return thermal_max_scale.load(std::memory_order_relaxed); }
	float get_thermal_fps_cap() const { return thermal_fps_cap.load(std::memory_order_relaxed); }

	RenderingQuality();
	~RenderingQuality();
};

VARIANT_ENUM_CAST(RenderingQuality::Level);
VARIANT_ENUM_CAST(RenderingQuality::Group);
VARIANT_ENUM_CAST(RenderingQuality::Source);
