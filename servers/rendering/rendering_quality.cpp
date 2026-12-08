/**************************************************************************/
/*  rendering_quality.cpp                                                 */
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

#include "rendering_quality.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/io/config_file.h"
#include "servers/rendering/rendering_server.h"

RenderingQuality *RenderingQuality::singleton = nullptr;

static const char *_group_names[RenderingQuality::GROUP_MAX] = {
	"textures",
	"geometry",
	"shadows",
	"path_tracing",
	"reflections",
	"volumetrics",
	"vegetation",
	"effects",
	"post_process",
};

const char *RenderingQuality::get_group_name(Group p_group) {
	ERR_FAIL_INDEX_V(p_group, GROUP_MAX, "");
	return _group_names[p_group];
}

// The engine's own rows. Low, Medium, High, Ultra; Variant() keeps the project's value (High always does).
void RenderingQuality::_register_engine_rows() {
	const Variant keep;
	auto row = [this](Group p_group, const char *p_setting, const Variant &p_low, const Variant &p_medium, const Variant &p_high, const Variant &p_ultra) {
		Row r;
		r.group = p_group;
		r.setting = p_setting;
		r.values[LEVEL_LOW] = p_low;
		r.values[LEVEL_MEDIUM] = p_medium;
		r.values[LEVEL_HIGH] = p_high;
		r.values[LEVEL_ULTRA] = p_ultra;
		rows.push_back(r);
	};

	// Textures: streamed textures capped at 1K and 2K, with a budget that only frees what nothing samples
	// (rendering/textures/streaming/keep_visible_ms). Ultra: no cap, as High.
	row(GROUP_TEXTURES, "rendering/textures/streaming/max_resolution", 1024, 2048, keep, keep);
	row(GROUP_TEXTURES, "rendering/textures/streaming/memory_budget_enabled", true, true, keep, keep);
	row(GROUP_TEXTURES, "rendering/textures/streaming/memory_budget_mb", 1536, 3072, keep, keep);

	// Geometry: the viewports' mesh LOD threshold scaled (raster and, with rendering/pathtracing/mesh_lod, the
	// path tracer, which picks the same level). Ultra draws every mesh whole at every distance.
	row(GROUP_GEOMETRY, "rendering/mesh_lod/lod_change/quality_scale", 4.0, 2.0, keep, 0.0);
	row(GROUP_GEOMETRY, "rendering/pathtracing/cull_min_size", 0.1, 0.05, keep, keep);

	// Shadows.
	row(GROUP_SHADOWS, "rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame", true, keep, keep, keep);

	// Path tracing.
	row(GROUP_PATH_TRACING, "rendering/pathtracing/caustics", false, keep, keep, keep);
	row(GROUP_PATH_TRACING, "rendering/pathtracing/transmission_bounces", 2, 3, keep, keep);
	row(GROUP_PATH_TRACING, "rendering/pathtracing/max_transparency_layers", 2, 3, keep, keep);

	// Reflections: probes set to update always refresh fewer faces a frame.
	row(GROUP_REFLECTIONS, "rendering/reflections/reflection_probes/update_always_faces_per_frame", 1, 2, keep, keep);

	// Volumetrics: a coarser froxel grid, and no traced fog shadows at Low (the shadow maps still shade it).
	// Ultra: a fine grid for ground mist banks (as Assassin's Creed IV's 160x90x128); about twelve times the
	// froxels of the default 64/64 grid, and twelve times the traced fog shadow rays.
	row(GROUP_VOLUMETRICS, "rendering/environment/volumetric_fog/volume_size", 32, 48, keep, 160);
	row(GROUP_VOLUMETRICS, "rendering/environment/volumetric_fog/volume_depth", 32, 48, keep, 128);
	row(GROUP_VOLUMETRICS, "rendering/pathtracing/volumetric_fog_shadows", false, keep, keep, keep);

	// Effects: the screen-space passes (raster) at lower quality presets.
	row(GROUP_EFFECTS, "rendering/environment/ssao/quality", 0, 1, keep, keep);
	row(GROUP_EFFECTS, "rendering/environment/ssil/quality", 0, 1, keep, keep);
	row(GROUP_EFFECTS, "rendering/environment/subsurface_scattering/subsurface_scattering_quality", 1, keep, keep, keep);
	// The ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md): never below High. Paulo (8 Dec): High uses it
	// once the 4090 gate passes, by turning the project default of rendering/raytraced_gi/enabled on; until then
	// High keeps it off. Ultra path traces (the tier stays out of path traced views).
	row(GROUP_EFFECTS, "rendering/raytraced_gi/enabled", false, false, keep, keep);

	// Post-processing: glow upscaled linearly at Low.
	row(GROUP_POST_PROCESS, "rendering/environment/glow/upscale_mode", 0, keep, keep, keep);

	// Vegetation has no engine rows: the systems that scatter it register theirs or follow group_changed.
}

// Settings the renderer reads only at startup; the ladder hands them over through the server's own setters.
void RenderingQuality::_push_startup_settings(Group p_group) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	switch (p_group) {
		case GROUP_VOLUMETRICS:
			rs->environment_set_volumetric_fog_volume_size(GLOBAL_GET("rendering/environment/volumetric_fog/volume_size"), GLOBAL_GET("rendering/environment/volumetric_fog/volume_depth"));
			break;
		case GROUP_EFFECTS:
			rs->environment_set_ssao_quality(RSE::EnvironmentSSAOQuality(int(GLOBAL_GET("rendering/environment/ssao/quality"))), GLOBAL_GET("rendering/environment/ssao/half_size"), GLOBAL_GET("rendering/environment/ssao/adaptive_target"), GLOBAL_GET("rendering/environment/ssao/blur_passes"), GLOBAL_GET("rendering/environment/ssao/fadeout_from"), GLOBAL_GET("rendering/environment/ssao/fadeout_to"));
			rs->environment_set_ssil_quality(RSE::EnvironmentSSILQuality(int(GLOBAL_GET("rendering/environment/ssil/quality"))), GLOBAL_GET("rendering/environment/ssil/half_size"), GLOBAL_GET("rendering/environment/ssil/adaptive_target"), GLOBAL_GET("rendering/environment/ssil/blur_passes"), GLOBAL_GET("rendering/environment/ssil/fadeout_from"), GLOBAL_GET("rendering/environment/ssil/fadeout_to"));
			rs->sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality(int(GLOBAL_GET("rendering/environment/subsurface_scattering/subsurface_scattering_quality"))));
			break;
		case GROUP_POST_PROCESS:
			rs->environment_glow_set_use_bicubic_upscale(int(GLOBAL_GET("rendering/environment/glow/upscale_mode")) > 0);
			break;
		default:
			break;
	}
}

void RenderingQuality::_apply_group(Group p_group) {
	_apply_group_at(p_group, get_effective_group_level(p_group));
}

void RenderingQuality::_apply_group_at(Group p_group, Level p_level) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return; // The editor keeps the project's settings as written; the ladder applies when the project runs.
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Level group_level = p_level;
	applying = true;
	bool changed = false;
	for (const Row &r : rows) {
		if (r.group != p_group || !ps->has_setting(r.setting)) {
			continue;
		}
		if (!project_values.has(r.setting)) {
			project_values[r.setting] = ps->get_setting(r.setting);
		}
		const Variant &wanted = r.values[group_level].get_type() == Variant::NIL ? project_values[r.setting] : r.values[group_level];
		if (ps->get_setting(r.setting) != wanted) {
			ps->set_setting(r.setting, wanted);
			changed = true;
		}
	}
	applying = false;
	if (changed) {
		_push_startup_settings(p_group);
	}
	emit_signal(SNAME("group_changed"), p_group, group_level);
}

void RenderingQuality::set_level(Level p_level) {
	ERR_FAIL_INDEX(p_level, LEVEL_MAX);
	set_by_call = true;
	transient = false;
	level = p_level;
	source = SOURCE_USER;
	for (int g = 0; g < GROUP_MAX; g++) {
		_apply_group(Group(g));
	}
	_save_choice();
	emit_signal(SNAME("level_changed"), level);
}

void RenderingQuality::_apply_levels(Level p_level, const int *p_groups) {
	transient = false;
	level = p_level;
	for (int g = 0; g < GROUP_MAX; g++) {
		group_levels[g] = p_groups[g];
		_apply_group(Group(g));
	}
	emit_signal(SNAME("level_changed"), level);
}

// Automatic levels (docs/ideas/quality-and-budgets.md, "First-run pick").

bool RenderingQuality::_can_remember() const {
	return !Engine::get_singleton()->is_editor_hint() && bool(GLOBAL_GET("rendering/quality/remember_choice"));
}

String RenderingQuality::_adapter_id() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return String();
	}
	return rs->get_video_adapter_vendor() + " " + rs->get_video_adapter_name();
}

void RenderingQuality::_save_choice() {
	if (!_can_remember()) {
		return;
	}
	Ref<ConfigFile> cf;
	cf.instantiate();
	static const char *source_names[] = { "project", "user", "auto" };
	cf->set_value("quality", "source", source_names[source]);
	cf->set_value("quality", "level", int(level));
	for (int g = 0; g < GROUP_MAX; g++) {
		cf->set_value("groups", _group_names[g], group_levels[g]);
	}
	if (source == SOURCE_AUTO) {
		cf->set_value("auto", "adapter", auto_adapter);
		cf->set_value("auto", "results", auto_results);
	}
	const Error err = cf->save("user://rendering_quality.cfg");
	if (err != OK) {
		WARN_PRINT("RenderingQuality: could not save user://rendering_quality.cfg.");
	}
}

void RenderingQuality::_load_choice(bool p_apply) {
	if (!_can_remember()) {
		return;
	}
	Ref<ConfigFile> cf;
	cf.instantiate();
	if (cf->load("user://rendering_quality.cfg") != OK) {
		return;
	}
	const String src = cf->get_value("quality", "source", "project");
	if (src == "user") {
		source = SOURCE_USER;
	} else if (src == "auto") {
		source = SOURCE_AUTO;
		auto_adapter = cf->get_value("auto", "adapter", String());
		auto_results = cf->get_value("auto", "results", Dictionary());
	} else {
		return;
	}
	if (!p_apply) {
		return;
	}
	int groups[GROUP_MAX];
	for (int g = 0; g < GROUP_MAX; g++) {
		groups[g] = CLAMP(int(cf->get_value("groups", _group_names[g], -1)), -1, LEVEL_MAX - 1);
	}
	_apply_levels(Level(CLAMP(int(cf->get_value("quality", "level", int(level))), 0, LEVEL_MAX - 1)), groups);
}

bool RenderingQuality::needs_auto_detect() const {
	if (Engine::get_singleton()->is_editor_hint() || !bool(GLOBAL_GET("rendering/quality/auto_detect"))) {
		return false;
	}
	switch (source) {
		case SOURCE_USER:
			return false;
		case SOURCE_AUTO:
			return auto_adapter != _adapter_id(); // Measured on another video adapter: measure again.
		default:
			return true;
	}
}

bool RenderingQuality::apply_auto_level(Level p_level, const Dictionary &p_results) {
	ERR_FAIL_INDEX_V(p_level, LEVEL_MAX, false);
	if (source == SOURCE_USER) {
		restore_chosen_levels();
		return false; // The player chose by hand.
	}
	set_by_call = true;
	source = SOURCE_AUTO;
	auto_adapter = _adapter_id();
	auto_results = p_results;
	int groups[GROUP_MAX];
	for (int g = 0; g < GROUP_MAX; g++) {
		groups[g] = -1; // The pick is one level; the project's per-group levels do not survive it.
	}
	_apply_levels(p_level, groups);
	_save_choice();
	return true;
}

void RenderingQuality::forget_choice() {
	source = SOURCE_PROJECT;
	auto_adapter = String();
	auto_results = Dictionary();
	if (_can_remember()) {
		Ref<ConfigFile> cf;
		cf.instantiate();
		cf->set_value("quality", "source", "project");
		cf->save("user://rendering_quality.cfg");
	}
}

void RenderingQuality::apply_level_transient(Level p_level) {
	ERR_FAIL_INDEX(p_level, LEVEL_MAX);
	transient = true;
	for (int g = 0; g < GROUP_MAX; g++) {
		_apply_group_at(Group(g), p_level);
	}
}

void RenderingQuality::restore_chosen_levels() {
	if (!transient) {
		return;
	}
	transient = false;
	for (int g = 0; g < GROUP_MAX; g++) {
		_apply_group(Group(g));
	}
}

void RenderingQuality::set_group_level(Group p_group, int p_level) {
	ERR_FAIL_INDEX(p_group, GROUP_MAX);
	ERR_FAIL_COND(p_level < -1 || p_level >= LEVEL_MAX);
	set_by_call = true;
	group_levels[p_group] = p_level;
	if (source != SOURCE_USER) {
		// A hand change to one group makes the whole set the player's: keep the other groups where they are.
		source = SOURCE_USER;
	}
	_apply_group(p_group);
	_save_choice();
}

int RenderingQuality::get_group_level(Group p_group) const {
	ERR_FAIL_INDEX_V(p_group, GROUP_MAX, -1);
	return group_levels[p_group];
}

RenderingQuality::Level RenderingQuality::get_effective_group_level(Group p_group) const {
	ERR_FAIL_INDEX_V(p_group, GROUP_MAX, level);
	return group_levels[p_group] < 0 ? level : Level(group_levels[p_group]);
}

void RenderingQuality::register_setting(Group p_group, const String &p_setting, const Array &p_values) {
	ERR_FAIL_INDEX(p_group, GROUP_MAX);
	ERR_FAIL_COND_MSG(p_values.size() != LEVEL_MAX, "RenderingQuality.register_setting() takes one value per level: Low, Medium, High, Ultra (null keeps the project's value).");
	unregister_setting(p_setting);
	Row r;
	r.group = p_group;
	r.setting = p_setting;
	for (int i = 0; i < LEVEL_MAX; i++) {
		r.values[i] = p_values[i];
	}
	rows.push_back(r);
	_apply_group(p_group);
}

void RenderingQuality::unregister_setting(const String &p_setting) {
	for (uint32_t i = 0; i < rows.size(); i++) {
		if (rows[i].setting == p_setting) {
			if (project_values.has(p_setting) && !Engine::get_singleton()->is_editor_hint()) {
				applying = true;
				ProjectSettings::get_singleton()->set_setting(p_setting, project_values[p_setting]);
				applying = false;
				project_values.erase(p_setting);
				_push_startup_settings(rows[i].group);
			}
			rows.remove_at(i);
			return;
		}
	}
}

Dictionary RenderingQuality::get_group_settings(Group p_group, Level p_level) const {
	Dictionary d;
	ERR_FAIL_INDEX_V(p_group, GROUP_MAX, d);
	ERR_FAIL_INDEX_V(p_level, LEVEL_MAX, d);
	for (const Row &r : rows) {
		if (r.group == p_group) {
			const Variant *project = project_values.getptr(r.setting);
			d[r.setting] = r.values[p_level].get_type() != Variant::NIL ? r.values[p_level] : (project ? *project : ProjectSettings::get_singleton()->get_setting(r.setting));
		}
	}
	return d;
}

bool RenderingQuality::_read_project_levels(int &r_level, int *r_groups) const {
	bool changed = false;
	r_level = CLAMP(int(GLOBAL_GET("rendering/quality/level")), 0, LEVEL_MAX - 1);
	changed = r_level != seen_level;
	for (int g = 0; g < GROUP_MAX; g++) {
		r_groups[g] = CLAMP(int(GLOBAL_GET(vformat("rendering/quality/groups/%s", _group_names[g]))), -1, LEVEL_MAX - 1);
		changed = changed || r_groups[g] != seen_group_levels[g];
	}
	return changed;
}

void RenderingQuality::apply_project_settings() {
	int project_level = 0;
	_read_project_levels(project_level, seen_group_levels);
	seen_level = project_level;
	level = Level(project_level);
	for (int g = 0; g < GROUP_MAX; g++) {
		group_levels[g] = seen_group_levels[g];
	}
	for (int g = 0; g < GROUP_MAX; g++) {
		_apply_group(Group(g));
	}
	emit_signal(SNAME("level_changed"), level);
}

// Once every server and module has defined its settings: the project's levels, unless a script already chose
// some (then those again, now that every row's setting exists).
void RenderingQuality::_startup() {
	if (!set_by_call) {
		apply_project_settings();
		_load_choice(true); // The player's (or an automatic) choice from an earlier run, over the project's.
		return;
	}
	int groups[GROUP_MAX];
	_read_project_levels(seen_level, groups);
	for (int g = 0; g < GROUP_MAX; g++) {
		seen_group_levels[g] = groups[g];
		_apply_group(Group(g));
	}
}

void RenderingQuality::_on_settings_changed() {
	if (applying || seen_level == -2) {
		return;
	}
	int project_level = 0;
	int groups[GROUP_MAX];
	if (_read_project_levels(project_level, groups)) {
		apply_project_settings();
	}
}

void RenderingQuality::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_level", "level"), &RenderingQuality::set_level);
	ClassDB::bind_method(D_METHOD("get_level"), &RenderingQuality::get_level);
	ClassDB::bind_method(D_METHOD("set_group_level", "group", "level"), &RenderingQuality::set_group_level);
	ClassDB::bind_method(D_METHOD("get_group_level", "group"), &RenderingQuality::get_group_level);
	ClassDB::bind_method(D_METHOD("get_effective_group_level", "group"), &RenderingQuality::get_effective_group_level);
	ClassDB::bind_method(D_METHOD("register_setting", "group", "setting", "values"), &RenderingQuality::register_setting);
	ClassDB::bind_method(D_METHOD("unregister_setting", "setting"), &RenderingQuality::unregister_setting);
	ClassDB::bind_method(D_METHOD("get_group_settings", "group", "level"), &RenderingQuality::get_group_settings);
	ClassDB::bind_method(D_METHOD("apply_project_settings"), &RenderingQuality::apply_project_settings);
	ClassDB::bind_method(D_METHOD("get_level_source"), &RenderingQuality::get_level_source);
	ClassDB::bind_method(D_METHOD("needs_auto_detect"), &RenderingQuality::needs_auto_detect);
	ClassDB::bind_method(D_METHOD("apply_auto_level", "level", "results"), &RenderingQuality::apply_auto_level);
	ClassDB::bind_method(D_METHOD("get_auto_results"), &RenderingQuality::get_auto_results);
	ClassDB::bind_method(D_METHOD("forget_choice"), &RenderingQuality::forget_choice);

	ADD_SIGNAL(MethodInfo("level_changed", PropertyInfo(Variant::INT, "level", PROPERTY_HINT_ENUM, "Low,Medium,High,Ultra")));
	ADD_SIGNAL(MethodInfo("group_changed", PropertyInfo(Variant::INT, "group"), PropertyInfo(Variant::INT, "level")));

	BIND_ENUM_CONSTANT(LEVEL_LOW);
	BIND_ENUM_CONSTANT(LEVEL_MEDIUM);
	BIND_ENUM_CONSTANT(LEVEL_HIGH);
	BIND_ENUM_CONSTANT(LEVEL_ULTRA);
	BIND_ENUM_CONSTANT(LEVEL_MAX);

	BIND_ENUM_CONSTANT(GROUP_TEXTURES);
	BIND_ENUM_CONSTANT(GROUP_GEOMETRY);
	BIND_ENUM_CONSTANT(GROUP_SHADOWS);
	BIND_ENUM_CONSTANT(GROUP_PATH_TRACING);
	BIND_ENUM_CONSTANT(GROUP_REFLECTIONS);
	BIND_ENUM_CONSTANT(GROUP_VOLUMETRICS);
	BIND_ENUM_CONSTANT(GROUP_VEGETATION);
	BIND_ENUM_CONSTANT(GROUP_EFFECTS);
	BIND_ENUM_CONSTANT(GROUP_POST_PROCESS);
	BIND_ENUM_CONSTANT(GROUP_MAX);

	BIND_ENUM_CONSTANT(SOURCE_PROJECT);
	BIND_ENUM_CONSTANT(SOURCE_USER);
	BIND_ENUM_CONSTANT(SOURCE_AUTO);
}

RenderingQuality::RenderingQuality() {
	singleton = this;
	for (int g = 0; g < GROUP_MAX; g++) {
		group_levels[g] = -1;
		seen_group_levels[g] = -1;
	}
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/quality/level", PROPERTY_HINT_ENUM, "Low,Medium,High,Ultra"), int(LEVEL_HIGH));
	for (int g = 0; g < GROUP_MAX; g++) {
		GLOBAL_DEF(PropertyInfo(Variant::INT, vformat("rendering/quality/groups/%s", _group_names[g]), PROPERTY_HINT_ENUM, "Follow Level:-1,Low:0,Medium:1,High:2,Ultra:3"), -1);
	}
	// The first-run pick (QualityBenchmark) and keeping the player's choice between runs.
	GLOBAL_DEF("rendering/quality/auto_detect", true);
	GLOBAL_DEF("rendering/quality/remember_choice", true);
	_register_engine_rows();
	// Who chose, known before the first scene runs (needs_auto_detect); the levels apply at _startup().
	_load_choice(false);
	ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &RenderingQuality::_on_settings_changed));
	// Once every server and module has defined the settings the rows write.
	callable_mp(this, &RenderingQuality::_startup).call_deferred();
}

RenderingQuality::~RenderingQuality() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
