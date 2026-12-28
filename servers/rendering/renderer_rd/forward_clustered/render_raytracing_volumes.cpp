/**************************************************************************/
/*  render_raytracing_volumes.cpp                                         */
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

#include "render_raytracing_volumes.h"

#include "core/os/os.h"

RTSparseVolume RTVolumes::volume;
bool RTVolumes::present = false;
RTDenseVolumes RTVolumes::dense;
Mutex RTVolumes::dense_mutex;
SafeNumeric<uint64_t> RTVolumes::last_seen_usec;
SafeNumeric<uint64_t> RTVolumes::last_simulated_usec;

void RTVolumes::set_volume(const RTSparseVolume &p_volume) {
	volume = p_volume;
	present = p_volume.density.is_valid() && p_volume.table.is_valid();
	if (present) {
		const uint64_t now = MAX(OS::get_singleton()->get_ticks_usec(), uint64_t(1));
		last_seen_usec.set(now);
		last_simulated_usec.set(now);
	}
}

void RTVolumes::clear() {
	present = false;
	volume = RTSparseVolume();
}

bool RTVolumes::get_volume(RTSparseVolume &r_volume) {
	if (!present) {
		return false;
	}
	r_volume = volume;
	return true;
}

void RTVolumes::set_dense(const RTDenseVolumes &p_dense) {
	MutexLock lock(dense_mutex);
	dense = p_dense;
}

bool RTVolumes::get_dense(RTDenseVolumes &r_dense) {
	MutexLock lock(dense_mutex);
	if (!dense.texture.is_valid() || dense.boxes.is_empty()) {
		return false;
	}
	r_dense = dense;
	return true;
}

bool RTVolumes::seen_recently() {
	const uint64_t now = MAX(OS::get_singleton()->get_ticks_usec(), uint64_t(1));
	{
		MutexLock lock(dense_mutex);
		if (dense.texture.is_valid() && !dense.boxes.is_empty()) {
			last_seen_usec.set(now);
			return true;
		}
	}
	const uint64_t seen = last_seen_usec.get();
	return seen != 0 && now - MIN(seen, now) <= ELISION_WINDOW_USEC;
}

bool RTVolumes::simulated_seen_recently() {
	const uint64_t now = MAX(OS::get_singleton()->get_ticks_usec(), uint64_t(1));
	const uint64_t seen = last_simulated_usec.get();
	return seen != 0 && now - MIN(seen, now) <= ELISION_WINDOW_USEC;
}
