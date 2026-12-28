/**************************************************************************/
/*  shadow_turns.h                                                        */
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

// Which frames the sun's kept cascades are drawn in (docs/ideas/shadow-caching.md, "Turns by measured cost"). A cascade kept for 2
// or 4 frames can be drawn in any of as many turns, at the same cost over a second. What else a frame draws differs from one to
// the next too (the clouds' rays run every second frame), so the turns that level the frames depend on what each part
// costs on this GPU, in this scene. That is measured: the frame's GPU time is taken as a cost of its own for each of four
// frames in a row plus one for each cascade drawn, and trying one cascade after another in another turn tells them apart.
class ShadowTurns {
public:
	static constexpr int SLOTS = 4; // Frames in a row before the turns repeat.
	static constexpr int MAX_CASCADES = 3;
	static constexpr uint32_t WINDOW = 32; // Frames measured before looking at them.
	static constexpr uint32_t TRIAL = 24; // Frames measured with one cascade in another turn.
	static constexpr uint32_t REST = 600; // Frames between two trials, doubled up to REST_MAX while they change nothing.
	static constexpr uint32_t REST_MAX = 9600;

private:
	struct Row {
		int slot = 0;
		uint32_t drawn = 0;
		float msec = 0.0f;
	};
	static constexpr uint64_t PENDING = 8;
	struct Pending {
		uint64_t frame = UINT64_MAX;
		uint32_t drawn = 0;
	};

	int count = 0;
	int intervals[MAX_CASCADES] = {}; // 1, 2 or 4 frames.
	int turns[MAX_CASCADES] = {};
	int settled[MAX_CASCADES] = {}; // The turns outside a trial.

	Pending pending[PENDING]; // Drawn, not timed yet.
	uint64_t newest = 0;
	LocalVector<Row> rows;
	int trial = -1; // The cascade in another turn, -1: none.
	uint32_t trial_frames = 0;
	uint64_t trial_from = 0; // Earlier frames were drawn before it.
	uint32_t since_trial = 0;
	uint32_t uneven_windows = 0;
	uint32_t rest = 0;

	bool known = false; // The costs below are measured.
	float slot_msec[SLOTS] = {}; // A frame's without cascades.
	float cascade_msec[MAX_CASCADES] = {};

	static float _median(LocalVector<float> &r_values);
	bool _slot_medians(float r_msec[SLOTS], float &r_noise) const;
	void _predict(const int *p_turns, float r_msec[SLOTS]) const;
	static float _gain_min(float p_msec);
	bool _solve();
	void _choose(bool p_keep_if_close);
	void _look();
	void _set_trial(int p_cascade, uint64_t p_frame);

public:
	void reset();
	// The kept cascades, nearest first: how many frames each is kept for, and its turn until measured.
	void set_cascades(int p_count, const int *p_intervals, const int *p_turns);
	_FORCE_INLINE_ bool is_due(int p_cascade, uint64_t p_frame) const { return int(p_frame % uint64_t(intervals[p_cascade])) == turns[p_cascade]; }
	// A bit for each cascade this frame draws: those due, and any that could not be kept.
	void frame_drawn(uint64_t p_frame, uint32_t p_drawn);
	void frame_timed(uint64_t p_frame, float p_msec); // Some frames later.

	int get_turn(int p_cascade) const { return settled[p_cascade]; }
	bool is_measured() const { return known; }
	bool is_trying() const { return trial >= 0; }
	float get_cascade_msec(int p_cascade) const { return cascade_msec[p_cascade]; }
	float get_slot_msec(int p_slot) const { return slot_msec[p_slot]; }
};
