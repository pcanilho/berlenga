/**************************************************************************/
/*  quality_benchmark.cpp                                                 */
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

#include "quality_benchmark.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/path_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/curve.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_quality.h"
#include "servers/rendering/rendering_server.h"

float QualityBenchmark::_target_ms() const {
	float rate = target_frame_rate;
	if (rate <= 0.0f) {
		DisplayServer *ds = DisplayServer::get_singleton();
		rate = ds ? ds->screen_get_refresh_rate() : -1.0f;
		if (rate <= 0.0f) {
			rate = 60.0f;
		}
	}
	return 1000.0f / rate;
}

void QualityBenchmark::start() {
	if (running) {
		return;
	}
	RenderingQuality *rq = RenderingQuality::get_singleton();
	ERR_FAIL_NULL(rq);
	if (!RenderingDevice::get_singleton() || !is_inside_tree()) {
		// Headless, the Compatibility renderer or no tree: nothing to time.
		WARN_PRINT("QualityBenchmark: no rendering device to time; the quality level is left as it is.");
		call_deferred(SNAME("emit_signal"), SNAME("finished"), -1, Dictionary());
		return;
	}
	Camera3D *camera = Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	Path3D *path = Object::cast_to<Path3D>(get_node_or_null(path_path));
	ERR_FAIL_COND_MSG(!camera || !path || path->get_curve().is_null() || path->get_curve()->get_baked_length() <= 0.0f,
			"QualityBenchmark needs a Camera3D and a Path3D with a curve.");

	running = true;
	results = Dictionary();
	details = Dictionary();
	for (int i = 0; i < RenderingQuality::LEVEL_MAX; i++) {
		retried[i] = false;
	}
	best = -1;
	lowest_failed = RenderingQuality::LEVEL_MAX;
	saved_camera = camera->get_global_transform();
	saved_camera_current = camera->is_current();
	camera->make_current();
	// Untimed by the screen: frames run as fast as the machine draws them.
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds) {
		saved_vsync = ds->window_get_vsync_mode(DisplayServerEnums::MAIN_WINDOW_ID);
		ds->window_set_vsync_mode(DisplayServerEnums::VSYNC_DISABLED);
	}
	saved_max_fps = Engine::get_singleton()->get_max_fps();
	Engine::get_singleton()->set_max_fps(0);
	RS::get_singleton()->viewport_set_measure_render_time(get_viewport()->get_viewport_rid(), true);
	set_process_internal(true);
	_start_level(RenderingQuality::LEVEL_HIGH); // High first, then up or down: two or three passes.
}

void QualityBenchmark::stop() {
	if (!running) {
		return;
	}
	running = false;
	set_process_internal(false);
	RS::get_singleton()->viewport_set_measure_render_time(get_viewport()->get_viewport_rid(), false);
	Engine::get_singleton()->set_max_fps(saved_max_fps);
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds) {
		ds->window_set_vsync_mode(saved_vsync);
	}
	Camera3D *camera = Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	if (camera) {
		camera->set_global_transform(saved_camera);
		camera->set_current(saved_camera_current);
	}
	RenderingQuality::get_singleton()->restore_chosen_levels();
}

void QualityBenchmark::_start_level(int p_level) {
	current_level = p_level;
	level_time = 0.0f;
	warming = true;
	samples.clear();
	for (int i = 0; i < PART_MAX; i++) {
		part_samples[i].clear();
	}
	last_ticks = 0;
	RenderingQuality::get_singleton()->apply_level_transient(RenderingQuality::Level(p_level));
}

// The frame's cost, not its pace (pcanilho/berlenga#434): with vsync forced by a driver or compositor, the wall time
// between frames is the display's interval, and so is Performance's process time, which runs through the rendering
// server's sync and draw. The cost is the GPU's time for the viewport, or the CPU's work, whichever is longer: the
// main thread's own work (Engine::get_main_thread_work_usec(), physics and process steps before rendering's sync)
// plus the render thread's frame setup and viewport recording, counted as one chain (conservative when they
// overlap on separate threads). Only when the GPU reports nothing (no timestamp queries) does the wall time stand in.
float QualityBenchmark::_frame_cost_ms(float p_wall_ms, float *r_parts) const {
	RenderingServer *rs = RS::get_singleton();
	const RID vp = get_viewport()->get_viewport_rid();
	const float gpu_ms = float(rs->viewport_get_measured_render_time_gpu(vp));
	const float main_ms = float(Engine::get_singleton()->get_main_thread_work_usec()) / 1000.0f;
	const float render_ms = float(rs->get_frame_setup_time_cpu() + rs->viewport_get_measured_render_time_cpu(vp));
	r_parts[PART_GPU] = gpu_ms;
	r_parts[PART_MAIN] = main_ms;
	r_parts[PART_RENDER] = render_ms;
	r_parts[PART_WALL] = p_wall_ms;
	if (gpu_ms <= 0.0f) {
		return p_wall_ms;
	}
	return MAX(gpu_ms, main_ms + render_ms);
}

void QualityBenchmark::_process_frame(double p_delta) {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	const float frame_ms = last_ticks ? float(now - last_ticks) / 1000.0f : 0.0f;
	last_ticks = now;
	if (frame_ms > 0.0f) {
		level_time += frame_ms / 1000.0f; // Real time: the fly-through ignores Engine.time_scale.
	}

	Camera3D *camera = Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	Path3D *path = Object::cast_to<Path3D>(get_node_or_null(path_path));
	if (!camera || !path || path->get_curve().is_null()) {
		stop();
		emit_signal(SNAME("finished"), -1, results);
		return;
	}
	const Ref<Curve3D> curve = path->get_curve();
	if (warming) {
		// Untimed: the whole path, round and round, until pipelines and path tracer surfaces are ready (at least
		// warmup_seconds, at most five times that and ten seconds more), so a first pass is not timed compiling.
		const bool ready = RS::get_singleton()->get_rendering_not_ready_reasons().is_empty();
		if ((level_time >= warmup_seconds && ready) || level_time >= warmup_seconds * 5.0f + 10.0f) {
			warming = false;
			level_time = 0.0f;
		}
	}
	const float period = MAX(seconds_per_level, 0.001f);
	const float progress = warming ? Math::fmod(level_time / period, 1.0f) : CLAMP(level_time / period, 0.0f, 1.0f);
	const float offset = progress * curve->get_baked_length();
	// The curve's own frame (tilt applied): the camera looks along the path's -Z, like PathFollow3D.
	camera->set_global_transform(path->get_global_transform() * curve->sample_baked_with_rotation(offset, true, true));

	if (!warming && frame_ms > 0.0f) {
		float parts[PART_MAX];
		samples.push_back(_frame_cost_ms(frame_ms, parts));
		for (int i = 0; i < PART_MAX; i++) {
			part_samples[i].push_back(parts[i]);
		}
	}
	if (!warming && level_time >= period) {
		_finish_level();
	}
}

void QualityBenchmark::_finish_level() {
	float value = 1e9f;
	if (!samples.is_empty()) {
		samples.sort();
		value = samples[MIN(uint32_t(percentile * float(samples.size())), samples.size() - 1)];
	}
	if (results.has(current_level)) {
		value = MIN(value, float(results[current_level])); // A second pass (a near miss): the steadier of the two.
	}
	const float threshold = _target_ms() * (1.0f - margin);
	if (value > threshold && value <= threshold * 1.15f && !retried[current_level]) {
		// A near miss can be a stray hitch (a background task, a driver's own work): fly that level once more.
		retried[current_level] = true;
		results[current_level] = value;
		_start_level(current_level);
		return;
	}
	results[current_level] = value;
	// What each part took at the same percentile, to tell a GPU-bound level from a CPU-bound one (and spot waits).
	static const char *part_names[PART_MAX] = { "gpu_ms", "main_ms", "render_ms", "wall_ms" };
	Dictionary parts;
	for (int i = 0; i < PART_MAX; i++) {
		LocalVector<float> &ps = part_samples[i];
		if (ps.is_empty()) {
			continue;
		}
		ps.sort();
		parts[part_names[i]] = ps[MIN(uint32_t(percentile * float(ps.size())), ps.size() - 1)];
	}
	parts["frames"] = int(samples.size());
	details[current_level] = parts;
	const bool holds = value <= threshold;
	emit_signal(SNAME("level_measured"), current_level, value, holds);
	int next = -1;
	if (holds) {
		best = MAX(best, current_level);
		if (current_level + 1 < lowest_failed && current_level + 1 < RenderingQuality::LEVEL_MAX && !results.has(current_level + 1)) {
			next = current_level + 1;
		}
	} else {
		lowest_failed = MIN(lowest_failed, current_level);
		if (best < 0 && current_level > 0) {
			next = current_level - 1;
		}
	}
	if (next >= 0) {
		_start_level(next);
	} else {
		_finish();
	}
}

void QualityBenchmark::_finish() {
	const int picked = MAX(best, 0); // Nothing holds the target: Low.
	Dictionary out = results.duplicate();
	stop();
	if (apply_result) {
		Dictionary record;
		record["frame_ms"] = out;
		record["target_ms"] = _target_ms();
		record["percentile"] = percentile;
		RenderingQuality::get_singleton()->apply_auto_level(RenderingQuality::Level(picked), record);
	}
	emit_signal(SNAME("finished"), picked, out);
}

void QualityBenchmark::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint() || !run_on_first_launch) {
				break;
			}
			RenderingQuality *rq = RenderingQuality::get_singleton();
			if (rq && rq->needs_auto_detect()) {
				callable_mp(this, &QualityBenchmark::start).call_deferred();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (running) {
				_process_frame(get_process_delta_time());
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			stop();
		} break;
	}
}

PackedStringArray QualityBenchmark::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
	if (!Object::cast_to<Camera3D>(get_node_or_null(camera_path))) {
		warnings.push_back(RTR("Set a Camera3D to fly."));
	}
	if (!Object::cast_to<Path3D>(get_node_or_null(path_path))) {
		warnings.push_back(RTR("Set a Path3D for the fly-through."));
	}
	return warnings;
}

void QualityBenchmark::set_camera_path(const NodePath &p_path) {
	camera_path = p_path;
	update_configuration_warnings();
}
NodePath QualityBenchmark::get_camera_path() const { return camera_path; }
void QualityBenchmark::set_path_path(const NodePath &p_path) {
	path_path = p_path;
	update_configuration_warnings();
}
NodePath QualityBenchmark::get_path_path() const { return path_path; }
void QualityBenchmark::set_seconds_per_level(float p_seconds) { seconds_per_level = MAX(p_seconds, 0.1f); }
float QualityBenchmark::get_seconds_per_level() const { return seconds_per_level; }
void QualityBenchmark::set_warmup_seconds(float p_seconds) { warmup_seconds = MAX(p_seconds, 0.0f); }
float QualityBenchmark::get_warmup_seconds() const { return warmup_seconds; }
void QualityBenchmark::set_target_frame_rate(float p_rate) { target_frame_rate = MAX(p_rate, 0.0f); }
float QualityBenchmark::get_target_frame_rate() const { return target_frame_rate; }
void QualityBenchmark::set_percentile(float p_percentile) { percentile = CLAMP(p_percentile, 0.5f, 1.0f); }
float QualityBenchmark::get_percentile() const { return percentile; }
void QualityBenchmark::set_margin(float p_margin) { margin = CLAMP(p_margin, 0.0f, 0.9f); }
float QualityBenchmark::get_margin() const { return margin; }
void QualityBenchmark::set_run_on_first_launch(bool p_enable) { run_on_first_launch = p_enable; }
bool QualityBenchmark::get_run_on_first_launch() const { return run_on_first_launch; }
void QualityBenchmark::set_apply_result(bool p_enable) { apply_result = p_enable; }
bool QualityBenchmark::get_apply_result() const { return apply_result; }

void QualityBenchmark::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_camera_path", "path"), &QualityBenchmark::set_camera_path);
	ClassDB::bind_method(D_METHOD("get_camera_path"), &QualityBenchmark::get_camera_path);
	ClassDB::bind_method(D_METHOD("set_path_path", "path"), &QualityBenchmark::set_path_path);
	ClassDB::bind_method(D_METHOD("get_path_path"), &QualityBenchmark::get_path_path);
	ClassDB::bind_method(D_METHOD("set_seconds_per_level", "seconds"), &QualityBenchmark::set_seconds_per_level);
	ClassDB::bind_method(D_METHOD("get_seconds_per_level"), &QualityBenchmark::get_seconds_per_level);
	ClassDB::bind_method(D_METHOD("set_warmup_seconds", "seconds"), &QualityBenchmark::set_warmup_seconds);
	ClassDB::bind_method(D_METHOD("get_warmup_seconds"), &QualityBenchmark::get_warmup_seconds);
	ClassDB::bind_method(D_METHOD("set_target_frame_rate", "rate"), &QualityBenchmark::set_target_frame_rate);
	ClassDB::bind_method(D_METHOD("get_target_frame_rate"), &QualityBenchmark::get_target_frame_rate);
	ClassDB::bind_method(D_METHOD("set_percentile", "percentile"), &QualityBenchmark::set_percentile);
	ClassDB::bind_method(D_METHOD("get_percentile"), &QualityBenchmark::get_percentile);
	ClassDB::bind_method(D_METHOD("set_margin", "margin"), &QualityBenchmark::set_margin);
	ClassDB::bind_method(D_METHOD("get_margin"), &QualityBenchmark::get_margin);
	ClassDB::bind_method(D_METHOD("set_run_on_first_launch", "enable"), &QualityBenchmark::set_run_on_first_launch);
	ClassDB::bind_method(D_METHOD("get_run_on_first_launch"), &QualityBenchmark::get_run_on_first_launch);
	ClassDB::bind_method(D_METHOD("set_apply_result", "enable"), &QualityBenchmark::set_apply_result);
	ClassDB::bind_method(D_METHOD("get_apply_result"), &QualityBenchmark::get_apply_result);
	ClassDB::bind_method(D_METHOD("start"), &QualityBenchmark::start);
	ClassDB::bind_method(D_METHOD("stop"), &QualityBenchmark::stop);
	ClassDB::bind_method(D_METHOD("is_running"), &QualityBenchmark::is_running);
	ClassDB::bind_method(D_METHOD("get_results"), &QualityBenchmark::get_results);
	ClassDB::bind_method(D_METHOD("get_details"), &QualityBenchmark::get_details);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera_path", "get_camera_path");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Path3D"), "set_path_path", "get_path_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "seconds_per_level", PROPERTY_HINT_RANGE, "0.1,60,0.1,suffix:s"), "set_seconds_per_level", "get_seconds_per_level");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "warmup_seconds", PROPERTY_HINT_RANGE, "0,30,0.1,suffix:s"), "set_warmup_seconds", "get_warmup_seconds");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "target_frame_rate", PROPERTY_HINT_RANGE, "0,500,1,suffix:FPS"), "set_target_frame_rate", "get_target_frame_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "percentile", PROPERTY_HINT_RANGE, "0.5,1,0.01"), "set_percentile", "get_percentile");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "margin", PROPERTY_HINT_RANGE, "0,0.9,0.01"), "set_margin", "get_margin");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "run_on_first_launch"), "set_run_on_first_launch", "get_run_on_first_launch");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_result"), "set_apply_result", "get_apply_result");

	ADD_SIGNAL(MethodInfo("level_measured", PropertyInfo(Variant::INT, "level"), PropertyInfo(Variant::FLOAT, "frame_ms"), PropertyInfo(Variant::BOOL, "holds")));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::INT, "level"), PropertyInfo(Variant::DICTIONARY, "frame_ms")));
}
