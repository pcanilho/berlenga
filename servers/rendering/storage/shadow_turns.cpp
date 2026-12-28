/**************************************************************************/
/*  shadow_turns.cpp                                                      */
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

#include "shadow_turns.h"

#include "core/math/math_funcs.h"

float ShadowTurns::_median(LocalVector<float> &r_values) {
	r_values.sort();
	return r_values[r_values.size() / 2];
}

// Differences between frames under this are left alone.
float ShadowTurns::_gain_min(float p_msec) {
	return MAX(0.2f, p_msec * 0.02f);
}

// Each slot's median time, and by how much two of them may differ by chance.
bool ShadowTurns::_slot_medians(float r_msec[SLOTS], float &r_noise) const {
	for (int s = 0; s < SLOTS; s++) {
		LocalVector<float> values;
		for (const Row &row : rows) {
			if (row.slot == s) {
				values.push_back(row.msec);
			}
		}
		if (values.is_empty()) {
			return false;
		}
		r_msec[s] = _median(values);
	}
	LocalVector<float> errors;
	for (const Row &row : rows) {
		errors.push_back(Math::abs(row.msec - r_msec[row.slot]));
	}
	// The error of a slot's median, from the frames' median deviation, is 1.25 x 1.48 of it over the root of their number.
	r_noise = 4.0f * 1.85f * _median(errors) / Math::sqrt(float(rows.size()) / SLOTS);
	return true;
}

void ShadowTurns::_predict(const int *p_turns, float r_msec[SLOTS]) const {
	for (int s = 0; s < SLOTS; s++) {
		r_msec[s] = slot_msec[s];
		for (int c = 0; c < count; c++) {
			r_msec[s] += s % intervals[c] == p_turns[c] ? cascade_msec[c] : 0.0f;
		}
	}
}

// Least squares over the measured frames: a cost a slot, a cost a cascade, and a steady drift (a camera that walks into
// denser ground). A second time without the frames far from the first fit.
bool ShadowTurns::_solve() {
	// Only a slot measured both with a cascade and without it tells that cascade's cost.
	for (int c = 0; c < count; c++) {
		uint32_t seen[SLOTS][2] = {};
		for (const Row &row : rows) {
			seen[row.slot][(row.drawn >> c) & 1]++;
		}
		bool told = false;
		for (int s = 0; s < SLOTS; s++) {
			told = told || MIN(seen[s][0], seen[s][1]) >= TRIAL / SLOTS / 2;
		}
		if (!told) {
			return false;
		}
	}

	constexpr int UNKNOWNS = SLOTS + MAX_CASCADES + 1;
	const int used = SLOTS + count + 1;
	const auto coefficients = [&](uint32_t p_row, double r_values[UNKNOWNS]) {
		for (int i = 0; i < used; i++) {
			r_values[i] = 0.0;
		}
		r_values[rows[p_row].slot] = 1.0;
		for (int c = 0; c < count; c++) {
			r_values[SLOTS + c] = (rows[p_row].drawn >> c) & 1;
		}
		r_values[SLOTS + count] = double(p_row) / rows.size() - 0.5;
	};

	double result[UNKNOWNS] = {};
	float reject = Math::INF;
	for (int pass = 0; pass < 2; pass++) {
		double m[UNKNOWNS][UNKNOWNS + 1] = {};
		for (uint32_t r = 0; r < rows.size(); r++) {
			double a[UNKNOWNS];
			coefficients(r, a);
			double fit = 0.0;
			for (int i = 0; i < used; i++) {
				fit += a[i] * result[i];
			}
			if (Math::abs(rows[r].msec - fit) > reject) {
				continue;
			}
			for (int i = 0; i < used; i++) {
				for (int j = 0; j < used; j++) {
					m[i][j] += a[i] * a[j];
				}
				m[i][used] += a[i] * rows[r].msec;
			}
		}
		for (int i = 0; i < used; i++) {
			int pivot = i;
			for (int j = i + 1; j < used; j++) {
				pivot = Math::abs(m[j][i]) > Math::abs(m[pivot][i]) ? j : pivot;
			}
			if (Math::abs(m[pivot][i]) < 1e-6) {
				return false;
			}
			for (int k = 0; k <= used; k++) {
				SWAP(m[i][k], m[pivot][k]);
			}
			for (int j = 0; j < used; j++) {
				const double f = j == i ? 0.0 : m[j][i] / m[i][i];
				for (int k = i; k <= used; k++) {
					m[j][k] -= f * m[i][k];
				}
			}
		}
		for (int i = 0; i < used; i++) {
			result[i] = m[i][used] / m[i][i];
		}
		if (pass == 0) {
			LocalVector<float> errors;
			for (uint32_t r = 0; r < rows.size(); r++) {
				double a[UNKNOWNS];
				coefficients(r, a);
				double fit = 0.0;
				for (int i = 0; i < used; i++) {
					fit += a[i] * result[i];
				}
				errors.push_back(Math::abs(rows[r].msec - fit));
			}
			reject = MAX(_median(errors) * 4.5f, 0.05f); // 3 standard deviations.
		}
	}
	for (int s = 0; s < SLOTS; s++) {
		slot_msec[s] = result[s];
	}
	for (int c = 0; c < count; c++) {
		cascade_msec[c] = MAX(result[SLOTS + c], 0.0);
	}
	known = true;
	return true;
}

// The turns whose longest frame is the shortest: there are 32 ways at most.
void ShadowTurns::_choose(bool p_keep_if_close) {
	const auto longest = [&](const int *p_turns, float &r_sum) {
		float msec[SLOTS];
		_predict(p_turns, msec);
		float most = 0.0f;
		r_sum = 0.0f;
		for (float t : msec) {
			most = MAX(most, t);
			r_sum += t * t;
		}
		return most;
	};
	int best[MAX_CASCADES];
	int current[MAX_CASCADES] = {};
	float best_sum = 0.0f;
	float best_msec = longest(settled, best_sum);
	const float settled_msec = best_msec;
	for (int c = 0; c < MAX_CASCADES; c++) {
		best[c] = settled[c];
	}
	while (true) {
		float sum = 0.0f;
		const float msec = longest(current, sum);
		if (msec < best_msec - 0.01f || (msec < best_msec + 0.01f && sum < best_sum * 0.9999f)) {
			best_msec = msec;
			best_sum = sum;
			for (int c = 0; c < count; c++) {
				best[c] = current[c];
			}
		}
		int c = 0;
		while (c < count && ++current[c] == intervals[c]) {
			current[c++] = 0;
		}
		if (c == count) {
			break;
		}
	}
	if (p_keep_if_close && settled_msec - best_msec < _gain_min(settled_msec)) {
		rest = MIN(rest * 2, REST_MAX);
		return;
	}
	rest = REST;
	for (int c = 0; c < count; c++) {
		settled[c] = best[c];
	}
}

void ShadowTurns::_set_trial(int p_cascade, uint64_t p_frame) {
	trial = p_cascade;
	trial_frames = 0;
	trial_from = p_frame;
	for (int c = 0; c < count; c++) {
		turns[c] = c == trial ? (settled[c] + 1) % intervals[c] : settled[c];
	}
}

// A window is full: level enough, or as uneven as known to be the best there is, or worth a trial.
void ShadowTurns::_look() {
	float msec[SLOTS];
	float noise = 0.0f;
	if (!_slot_medians(msec, noise)) {
		rows.clear();
		return;
	}
	float least = msec[0];
	float most = msec[0];
	float mean = 0.0f;
	for (float t : msec) {
		least = MIN(least, t);
		most = MAX(most, t);
		mean += t / SLOTS;
	}
	const float uneven = MAX(_gain_min(most), noise);
	bool worth = most - least > uneven;
	if (worth && known) {
		float expected[SLOTS];
		_predict(settled, expected);
		float expected_mean = 0.0f;
		for (float t : expected) {
			expected_mean += t / SLOTS;
		}
		float off = 0.0f;
		for (int s = 0; s < SLOTS; s++) {
			off = MAX(off, Math::abs((msec[s] - mean) - (expected[s] - expected_mean)));
		}
		worth = since_trial >= rest && (off > uneven || since_trial >= REST_MAX);
	} else if (worth) {
		worth = since_trial >= rest;
	}
	uneven_windows = worth ? uneven_windows + 1 : 0;
	if (uneven_windows >= 2) { // Once may be chance.
		uneven_windows = 0;
		_set_trial(0, newest + 1); // Its rows add to this window's.
	} else {
		rows.clear();
	}
}

void ShadowTurns::reset() {
	*this = ShadowTurns();
}

void ShadowTurns::set_cascades(int p_count, const int *p_intervals, const int *p_turns) {
	p_count = MIN(p_count, MAX_CASCADES);
	bool same = p_count == count;
	for (int c = 0; same && c < p_count; c++) {
		same = intervals[c] == p_intervals[c];
	}
	if (same) {
		return;
	}
	const bool costs_hold = known && p_count == count;
	count = p_count;
	for (int c = 0; c < count; c++) {
		intervals[c] = p_intervals[c];
		settled[c] = p_turns[c] % p_intervals[c];
	}
	rows.clear();
	if (costs_hold) {
		_choose(false);
	} else {
		known = false;
		since_trial = 0;
		rest = 0;
	}
	_set_trial(-1, 0);
}

void ShadowTurns::frame_drawn(uint64_t p_frame, uint32_t p_drawn) {
	Pending &p = pending[p_frame % PENDING];
	p.frame = p_frame;
	p.drawn = p_drawn;
	newest = p_frame;
}

void ShadowTurns::frame_timed(uint64_t p_frame, float p_msec) {
	Pending &p = pending[p_frame % PENDING];
	if (p.frame != p_frame || count == 0 || !(p_msec > 0.0f)) {
		return;
	}
	p.frame = UINT64_MAX;
	since_trial++;
	if (trial >= 0 && p_frame < trial_from) {
		return;
	}
	rows.push_back({ int(p_frame % SLOTS), p.drawn, p_msec });
	if (trial < 0) {
		if (rows.size() >= WINDOW) {
			_look();
		}
		return;
	}
	if (++trial_frames < TRIAL) {
		return;
	}
	if (trial + 1 < count) {
		_set_trial(trial + 1, newest + 1);
		return;
	}
	if (_solve()) {
		_choose(true);
	} else {
		rest = CLAMP(rest * 2, REST, REST_MAX); // The camera turned all along: every cascade was drawn in every frame.
	}
	since_trial = 0;
	rows.clear();
	_set_trial(-1, 0);
}
