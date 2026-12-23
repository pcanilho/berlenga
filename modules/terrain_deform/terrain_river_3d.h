/**************************************************************************/
/*  terrain_river_3d.h                                                    */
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

#include "scene/3d/path_3d.h"

// A river drawn as a path under a TerrainGenerator3D, spring (first point) to mouth (last): a touch-up that cuts its
// channel through the generated ground and gets water along it. The bed only falls downstream: it cuts through what
// rises across the path (breaching, Lindsay 2016) with at least min_slope of fall, and on steep runs it drops in
// steps, a fall of fall_height or more with a plunge pool under each (step-pool reaches, Montgomery and Buffington
// 1997). The cross-section is the generator's own channel (docs/ideas/editor-tools.md "F. Drawn river").
class TerrainRiver3D : public Path3D {
	GDCLASS(TerrainRiver3D, Path3D);

	real_t width = 6.0;
	real_t depth = 1.5;
	real_t discharge = 2.0;
	real_t min_slope = 0.002;
	real_t fall_height = 2.0;
	real_t step_slope = 0.04;
	real_t pool_depth = 0.3;
	bool enabled = true;

	Rect2 published; // the ground the last change told the generator about
	bool change_queued = false;

	void _changed();
	void _announce();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The path in world XZ, spring to mouth, every p_spacing metres or so (the baked curve, so handles shape it).
	PackedVector2Array get_course(real_t p_spacing) const;
	// World XZ bounds of the channel with its banks.
	Rect2 get_world_rect() const;

	void set_width(real_t p_width);
	real_t get_width() const { return width; }
	void set_depth(real_t p_depth);
	real_t get_depth() const { return depth; }
	void set_discharge(real_t p_discharge);
	real_t get_discharge() const { return discharge; }
	void set_min_slope(real_t p_slope);
	real_t get_min_slope() const { return min_slope; }
	void set_fall_height(real_t p_height);
	real_t get_fall_height() const { return fall_height; }
	void set_step_slope(real_t p_slope);
	real_t get_step_slope() const { return step_slope; }
	void set_pool_depth(real_t p_depth);
	real_t get_pool_depth() const { return pool_depth; }
	void set_enabled(bool p_enabled);
	bool is_enabled() const { return enabled; }

	PackedStringArray get_configuration_warnings() const override;

	TerrainRiver3D();
};
