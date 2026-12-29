/**************************************************************************/
/*  water_light_map.h                                                     */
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

#include "core/math/color.h"
#include "core/math/rect2.h"
#include "core/math/vector4.h"
#include "core/object/ref_counted.h"
#include "core/templates/safe_refcount.h"
#include "servers/rendering/rendering_device.h"

// The sunlight a body of water mirrors onto what stands in and beside it: the moving net of light on a hull, a quay's
// wall, the underside of a bridge (docs/ideas/water-light.md). A small patch of the sea's own waves, repeating over the
// water, throws the sun's light up onto four level planes; materials with BaseMaterial3D.water_light (or
// BaseMaterial3D.get_water_light_shader_code()) go back down the mirrored ray to the water and read what was thrown.
//
// The map and what goes with it are global shader uniforms (water_light_*), so one water at a time holds them.

class WaterLightMapGPU : public RefCounted {
	GDSOFTCLASS(WaterLightMapGPU, RefCounted);

public:
	static constexpr int GRID = 96; // quads a side of the patch: 3.6 for the shortest wave
	static constexpr int PIECE = 8;
	static constexpr int MAP = 256;
	static constexpr int LEVELS = 9;
	static constexpr int WAVES = 48;
	static constexpr float PATCH = 8.0f; // m

	SafeFlag ready; // the map has been drawn once
	SafeFlag skipped; // nothing drew the water's world in 3D: the last map asked for was not drawn
	RID map; // RenderingServer's texture

	void rt_draw(Ref<WaterLightMapGPU> p_self, const PackedByteArray &p_waves, const Vector3 &p_sun, float p_slope, float p_flux, RID p_scenario);
	void rt_free(Ref<WaterLightMapGPU> p_self);

private:
	bool built = false;
	RID shaders[4], pipelines[5], uniform_sets[6];
	RID waves, lost, indices, index_array, sampler, slopes, blurred, map_rd, framebuffer;
	RID levels[LEVELS];

	bool _rt_build();
};

class WaterLightMap {
public:
	struct Sea {
		float wind_speed = 0.0f;
		Vector2 wind_direction = Vector2(1, 0);
		float amplitude = 1.0f; // PhysXWaterSurface3D.wave_amplitude: scales the wind sea's energy
		float fetch = 1000.0f;
		float depth = 1000.0f;

		bool operator==(const Sea &p_o) const { return wind_speed == p_o.wind_speed && wind_direction == p_o.wind_direction && amplitude == p_o.amplitude && fetch == p_o.fetch && depth == p_o.depth; }
	};

	// Every drawn frame, main thread. p_sun: the way the sun's light travels. p_light: what a white surface facing the
	// sun sends back of it. p_bounds: where the water is (world xz).
	// p_crest: how high its wind waves reach over the level (m); a swell is too long to stand in a low sun's way.
	void update(const Sea &p_sea, double p_time, const Vector3 &p_sun, const Color &p_light, float p_level, const Rect2 &p_bounds, float p_crest, RID p_scenario);
	void clear(); // gives the global uniforms back, and the map

	~WaterLightMap() { clear(); }

private:
	struct Wave {
		Vector2 across; // whole waves over the patch
		float phase = 0.0f;
		double frequency = 0.0;
	};

	static WaterLightMap *owner;

	Ref<WaterLightMapGPU> gpu;
	Sea sea;
	Sea drawn_sea; // the sea the waves were drawn from: the wind in steps, so a breeze that turns does not change them each frame
	Wave waves[WaterLightMapGPU::WAVES];
	float mean_square_slope = 0.0f;
	double last_time = -1.0;
	Vector3 last_sun;
	Vector4 sent_sun, sent_light, sent_bounds, sent_crest;
	bool map_sent = false;

	void _draw_waves();
	float _mirrored_share(float p_sun_up) const;
	void _send(const StringName &p_name, const Vector4 &p_value, Vector4 &r_sent);
};
