/**************************************************************************/
/*  render_raytracing_volumes.cpp                                         */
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

#include "render_raytracing_volumes.h"

RTSparseVolume RTVolumes::volume;
bool RTVolumes::present = false;
RTDenseVolumes RTVolumes::dense;
Mutex RTVolumes::dense_mutex;

void RTVolumes::set_volume(const RTSparseVolume &p_volume) {
	volume = p_volume;
	present = p_volume.density.is_valid() && p_volume.table.is_valid();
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
