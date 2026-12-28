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
#include "core/os/os.h"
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
	// The ground's page cache, pages a side: Call of Duty's terrain ladder (Etienne, Advances 2023: 16, 22, 30; its Ultra
	// is 42, 1.3 GB here). About 190, 360, 670 and 960 MB. Ground whose page has no slot takes the layer blend per pixel.
	row(GROUP_TEXTURES, "rendering/terrain/virtual_texture/cache_pages", 16, 22, keep, 36);

	// Geometry: the viewports' mesh LOD threshold scaled (raster and, with rendering/pathtracing/mesh_lod, the
	// path tracer, which picks the same level); above 1 also the ground's lod_error. Ultra draws every mesh whole at every distance.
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

	// Vegetation: the share of the undergrowth and of the grass blades drawn; trees keep their number. Unreal's foliage
	// levels (BaseScalability FoliageQuality@1 and @2: foliage.DensityScale and grass.DensityScale 0.4 and 0.8), whose
	// full density is this ladder's High.
	row(GROUP_VEGETATION, "rendering/vegetation/undergrowth_density", 0.4, 0.8, keep, keep);
	row(GROUP_VEGETATION, "rendering/vegetation/grass_density", 0.4, 0.8, keep, keep);
}

// Phone rows (docs/ideas/mobile-thermal-scaling.md): under the Mobile renderer these replace the rows above for the
// same setting, or add to them. High keeps the project's values, as everywhere.
void RenderingQuality::_register_phone_rows() {
	const Variant keep;
	auto row = [this](Group p_group, const char *p_setting, const Variant &p_low, const Variant &p_medium, const Variant &p_high, const Variant &p_ultra) {
		for (uint32_t i = 0; i < rows.size(); i++) {
			if (rows[i].setting == p_setting) {
				rows.remove_at(i);
				break;
			}
		}
		Row r;
		r.group = p_group;
		r.setting = p_setting;
		r.values[LEVEL_LOW] = p_low;
		r.values[LEVEL_MEDIUM] = p_medium;
		r.values[LEVEL_HIGH] = p_high;
		r.values[LEVEL_ULTRA] = p_ultra;
		rows.push_back(r);
	};

	// Textures: a phone shares its 4-8 GB (2022-24 mid range; 4 GB from the Apple A14) with the system and the CPU.
	// The desktop budgets (1.5 and 3 GB) would leave little; these keep about an eighth of 4 GB and a sixth of 6 GB.
	row(GROUP_TEXTURES, "rendering/textures/streaming/memory_budget_mb", 512, 1024, keep, keep);
	// The ground's page cache: 67, 90, 118 and 185 MB (docs/ideas/terrain-virtual-texture.md, "Pages on phones").
	row(GROUP_TEXTURES, "rendering/terrain/virtual_texture/cache_pages", 12, 14, 16, 20);

	// Vegetation: a step further down than the desktop rows (Unreal's FoliageQuality@1 at Medium; its @0 draws none, Low
	// keeps half of Medium so the ground does not go bare).
	row(GROUP_VEGETATION, "rendering/vegetation/undergrowth_density", 0.2, 0.4, keep, keep);
	row(GROUP_VEGETATION, "rendering/vegetation/grass_density", 0.2, 0.4, keep, keep);

	// Shadows: Unreal's lowest shadow scalability caps a cascade at 512 texels (BaseScalability ShadowQuality@0,
	// r.Shadow.MaxCSMResolution); the directional atlas holds the cascades two by two, so 1024.
	row(GROUP_SHADOWS, "rendering/lights_and_shadows/directional_shadow/size", 1024, keep, keep, keep);
	// Screen-space sun shadows: at High where a depth prepass is drawn anyway, at Ultra always (mobile/screen_space_shadows).
	row(GROUP_SHADOWS, "rendering/lights_and_shadows/mobile/screen_space_shadows", 0, 0, keep, 2);

	// Volumetrics: the Mobile froxel grid (rendering/environment/volumetric_fog/mobile/*, 48x32 by default) as the
	// desktop ladder's Low, and the desktop default at Ultra.
	row(GROUP_VOLUMETRICS, "rendering/environment/volumetric_fog/mobile/volume_size", 32, keep, keep, 64);
	row(GROUP_VOLUMETRICS, "rendering/environment/volumetric_fog/mobile/volume_depth", 32, keep, keep, 64);

	// Reflections: the Mobile SDFGI cascades at the Forward+ size at Ultra.
	row(GROUP_REFLECTIONS, "rendering/global_illumination/sdfgi/mobile/cascade_size", keep, keep, keep, 128);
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
		case GROUP_SHADOWS:
			rs->directional_shadow_atlas_set_size(GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/size"), GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/16_bits"));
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
	const int chosen = group_levels[p_group] < 0 ? int(level) : group_levels[p_group];
	return Level(MAX(chosen - thermal_quality_offset, int(LEVEL_LOW))); // Hot: thermal/quality_drop.
}

// Thermal steps (docs/ideas/mobile-thermal-scaling.md). The step is the larger of the state's (fair 1, serious 2,
// critical 4) and the headroom forecast's (Android's guidance: 0.85 may be LIGHT, 0.95 MODERATE, 1.0 SEVERE).
// Resolution goes first, then the frame rate (Netmarble's order, ADPF case study 2025); quality only if asked.
int RenderingQuality::_thermal_wanted_step(int &r_state, float &r_headroom) const {
	const OS *os = OS::get_singleton();
	r_state = int(os->get_thermal_state());
	r_headroom = os->get_thermal_headroom(MAX(int(GLOBAL_GET_CACHED(int, "rendering/quality/thermal/forecast_seconds")), 0));
	int step = 0;
	switch (r_state) {
		case OS::THERMAL_STATE_FAIR:
			step = 1;
			break;
		case OS::THERMAL_STATE_SERIOUS:
			step = 2;
			break;
		case OS::THERMAL_STATE_CRITICAL:
			step = 4;
			break;
		default:
			break;
	}
	if (r_headroom >= 1.0f) {
		step = MAX(step, 3);
	} else if (r_headroom >= 0.95f) {
		step = MAX(step, 2);
	} else if (r_headroom >= 0.85f) {
		step = MAX(step, 1);
	}
	return step;
}

void RenderingQuality::_set_thermal_step(int p_step, int p_state, float p_headroom) {
	static const char *state_names[] = { "unknown", "nominal", "fair", "serious", "critical" };
	print_line(vformat("THERMAL step %d -> %d (state %s, headroom %.2f)", thermal_step, p_step, state_names[CLAMP(p_state + 1, 0, 4)], p_headroom));
	thermal_step = p_step;

	// Steps 1 and 2: dynamic resolution's largest scale.
	float max_scale = 1.0f;
	if (p_step >= 2) {
		max_scale = CLAMP(float(GLOBAL_GET_CACHED(float, "rendering/quality/thermal/serious_max_scale")), 0.1f, 1.0f);
	} else if (p_step >= 1) {
		max_scale = CLAMP(float(GLOBAL_GET_CACHED(float, "rendering/quality/thermal/fair_max_scale")), 0.1f, 1.0f);
	}
	thermal_max_scale.store(max_scale, std::memory_order_relaxed);
	if (max_scale < 1.0f && !GLOBAL_GET_CACHED(bool, "rendering/scaling_3d/dynamic_resolution")) {
		print_line("THERMAL steps 1 and 2 change nothing: they cap rendering/scaling_3d/dynamic_resolution, which is off.");
	}

	// Steps 3 and 4: the frame rate cap at 0.75 and 0.5 of the target, never under thermal/min_fps.
	Engine *engine = Engine::get_singleton();
	if (p_step >= 3) {
		if (thermal_saved_max_fps < 0) {
			thermal_saved_max_fps = engine->get_max_fps();
		}
		float target = MAX(float(GLOBAL_GET_CACHED(float, "rendering/scaling_3d/dynamic_resolution_target_fps")), 1.0f);
		if (thermal_saved_max_fps > 0) {
			target = MIN(target, float(thermal_saved_max_fps));
		}
		const float min_fps = MAX(float(GLOBAL_GET_CACHED(float, "rendering/quality/thermal/min_fps")), 1.0f);
		const float cap = MIN(target, MAX(target * (p_step >= 4 ? 0.5f : 0.75f), min_fps));
		thermal_fps_cap.store(cap, std::memory_order_relaxed);
		engine->set_max_fps(int(Math::round(cap)));
	} else {
		thermal_fps_cap.store(0.0f, std::memory_order_relaxed);
		if (thermal_saved_max_fps >= 0) {
			engine->set_max_fps(thermal_saved_max_fps);
			thermal_saved_max_fps = -1;
		}
	}

	// Optional: the levels one lower from step 3, applied but never saved as the player's choice.
	const int offset = (p_step >= 3 && bool(GLOBAL_GET_CACHED(bool, "rendering/quality/thermal/quality_drop"))) ? 1 : 0;
	if (offset != thermal_quality_offset) {
		thermal_quality_offset = offset;
		if (!transient) {
			for (int g = 0; g < GROUP_MAX; g++) {
				_apply_group(Group(g));
			}
		}
	}
	emit_signal(SNAME("thermal_step_changed"), thermal_step);
}

void RenderingQuality::update_thermal() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (!GLOBAL_GET_CACHED(bool, "rendering/quality/thermal/enabled")) {
		if (thermal_step != 0) {
			_set_thermal_step(0, OS::THERMAL_STATE_UNKNOWN, -1.0f);
		}
		return;
	}
	// Twice a second: Android's headroom answers about once a second (NDK thermal reference).
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (thermal_last_eval_msec != 0 && now - thermal_last_eval_msec < 500) {
		return;
	}
	thermal_last_eval_msec = now;
	int state = 0;
	float headroom = -1.0f;
	const int wanted = _thermal_wanted_step(state, headroom);
	if (wanted > thermal_step) {
		// Hotter: at once (ADPF: reduce the workload immediately).
		thermal_lower_since_msec = 0;
		_set_thermal_step(wanted, state, headroom);
	} else if (wanted < thermal_step) {
		// Cooler: one step at a time, each after the lower step held for thermal/recover_seconds.
		const uint64_t recover_msec = uint64_t(MAX(float(GLOBAL_GET_CACHED(float, "rendering/quality/thermal/recover_seconds")), 0.0f) * 1000.0f);
		if (thermal_lower_since_msec == 0) {
			thermal_lower_since_msec = now;
		}
		if (now - thermal_lower_since_msec >= recover_msec) {
			thermal_lower_since_msec = now;
			_set_thermal_step(thermal_step - 1, state, headroom);
		}
	} else {
		thermal_lower_since_msec = 0;
	}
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
	if (OS::get_singleton()->get_current_rendering_method() == "mobile") {
		_register_phone_rows();
	}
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
	ClassDB::bind_method(D_METHOD("get_thermal_step"), &RenderingQuality::get_thermal_step);

	ADD_SIGNAL(MethodInfo("level_changed", PropertyInfo(Variant::INT, "level", PROPERTY_HINT_ENUM, "Low,Medium,High,Ultra")));
	ADD_SIGNAL(MethodInfo("group_changed", PropertyInfo(Variant::INT, "group"), PropertyInfo(Variant::INT, "level")));
	ADD_SIGNAL(MethodInfo("thermal_step_changed", PropertyInfo(Variant::INT, "step")));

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
	// Following the device's heat (docs/ideas/mobile-thermal-scaling.md): off by default.
	GLOBAL_DEF("rendering/quality/thermal/enabled", false);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/quality/thermal/fair_max_scale", PROPERTY_HINT_RANGE, "0.1,1,0.01"), 0.85);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/quality/thermal/serious_max_scale", PROPERTY_HINT_RANGE, "0.1,1,0.01"), 0.7);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/quality/thermal/min_fps", PROPERTY_HINT_RANGE, "1,240,1"), 30.0);
	GLOBAL_DEF("rendering/quality/thermal/quality_drop", false);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/quality/thermal/recover_seconds", PROPERTY_HINT_RANGE, "0,600,1,suffix:s"), 30.0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/quality/thermal/forecast_seconds", PROPERTY_HINT_RANGE, "0,60,1,suffix:s"), 10);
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
