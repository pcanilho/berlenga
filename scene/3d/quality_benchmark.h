/**************************************************************************/
/*  quality_benchmark.h                                                   */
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

#include "core/templates/local_vector.h"
#include "scene/main/node.h"
#include "servers/display/display_server_enums.h"

// The first-run quality pick (docs/ideas/quality-and-budgets.md, "First-run pick"). Flies a camera along a fixed
// path once per RenderingQuality level and picks the highest level whose frame times hold the target. Unreal's
// RunHardwareBenchmark scores a synthetic CPU and GPU test against per-group thresholds that each project tunes by
// hand; timing the game's own content at each level needs no thresholds and sees what the game draws (path
// tracing, streaming, fog). A choice the player made by hand is never overridden (RenderingQuality.get_level_source).
class QualityBenchmark : public Node {
	GDCLASS(QualityBenchmark, Node);

	NodePath camera_path;
	NodePath path_path; // A Path3D: the fly-through.
	float seconds_per_level = 6.0f;
	float warmup_seconds = 2.0f; // Not timed: pipelines compile, mips stream in, temporal history fills.
	float target_frame_rate = 0.0f; // 0: the screen's refresh rate (60 when unknown).
	float percentile = 0.95f; // The frame time that must hold the target: the 95th percentile ignores rare hitches.
	float margin = 0.1f; // Headroom for scenes heavier than the fly-through: the percentile must be within target*(1-margin).
	bool run_on_first_launch = true;
	bool apply_result = true;

	// The run.
	bool running = false;
	int current_level = -1;
	float level_time = 0.0f;
	bool warming = false;
	LocalVector<float> samples;
	Dictionary results; // Level -> the percentile frame time (ms).
	int best = -1;
	int lowest_failed = 4;
	DisplayServerEnums::VSyncMode saved_vsync = DisplayServerEnums::VSYNC_ENABLED;
	int saved_max_fps = 0;
	Transform3D saved_camera;
	bool saved_camera_current = false;
	uint64_t last_ticks = 0;

	float _target_ms() const;
	void _start_level(int p_level);
	void _finish_level();
	void _finish();
	void _process_frame(double p_delta);
	enum Part {
		PART_GPU,
		PART_MAIN,
		PART_RENDER,
		PART_WALL,
		PART_MAX,
	};
	LocalVector<float> part_samples[PART_MAX];
	Dictionary details; // Level -> each part at the percentile.
	bool retried[4] = {}; // A near miss flies once more (RenderingQuality::LEVEL_MAX levels).
	float _frame_cost_ms(float p_wall_ms, float *r_parts) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_camera_path(const NodePath &p_path);
	NodePath get_camera_path() const;
	void set_path_path(const NodePath &p_path);
	NodePath get_path_path() const;
	void set_seconds_per_level(float p_seconds);
	float get_seconds_per_level() const;
	void set_warmup_seconds(float p_seconds);
	float get_warmup_seconds() const;
	void set_target_frame_rate(float p_rate);
	float get_target_frame_rate() const;
	void set_percentile(float p_percentile);
	float get_percentile() const;
	void set_margin(float p_margin);
	float get_margin() const;
	void set_run_on_first_launch(bool p_enable);
	bool get_run_on_first_launch() const;
	void set_apply_result(bool p_enable);
	bool get_apply_result() const;

	// Measures from the next frame; finished() reports the level. Does nothing without a rendering device.
	void start();
	void stop();
	bool is_running() const { return running; }
	Dictionary get_results() const { return results; }
	// Per level: gpu_ms, main_ms, render_ms and wall_ms at the percentile, and the frames timed.
	Dictionary get_details() const { return details; }

	PackedStringArray get_configuration_warnings() const override;
};
