/**************************************************************************/
/*  terrain_data_map_3d.h                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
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

#pragma once

#include "modules/world/world_contracts.h"
#include "climate_recipe.h"

#include "scene/3d/node_3d.h"
#include "scene/resources/image_texture.h"

// Terrain analysis maps for placement (docs/ideas/terrain-data-maps.md): slope and aspect
// (Horn 1981), curvature (Zevenbergen and Thorne 1987), flow accumulation (multiple flow
// direction, Freeman 1991 / Quinn 1991 / Holmgren 1994, over a Priority-Flood filled surface,
// Barnes 2014), topographic wetness index (Beven and Kirkby 1979), water depth and signed
// distance to water (Felzenszwalb and Huttenlocher 2012). Baked on the CPU over a square
// centred on the node.
class TerrainDataMap3D : public Node3D, public WorldWaterProvider, public WorldClimateProvider {
	GDCLASS(TerrainDataMap3D, Node3D);

public:
	enum Channel {
		CHANNEL_HEIGHT,
		CHANNEL_SLOPE,
		CHANNEL_ASPECT,
		CHANNEL_CURVATURE,
		CHANNEL_FLOW,
		CHANNEL_WETNESS,
		CHANNEL_WATER_DEPTH,
		CHANNEL_WATER_DISTANCE,
		CHANNEL_SOIL_DEPTH, // Metres (geology_source only).
		CHANNEL_ROCK, // Bare rock exposure, 0 to 1 (geology_source only).
		CHANNEL_TALUS, // Scree cover, 0 to 1 (geology_source only).
		CHANNEL_SPRAY, // Waterfall spray potential, 0 to 1 (geology_source only).
		CHANNEL_MAX,
	};

	// Climate (bake_climate()): its own arrays and grid, never touched by bake().
	enum ClimateChannel {
		CLIMATE_TEMPERATURE_MEAN, // C at the surface
		CLIMATE_TEMPERATURE_JANUARY,
		CLIMATE_TEMPERATURE_JULY,
		CLIMATE_PRECIPITATION, // mm a year
		CLIMATE_SNOW_FRACTION, // share of the year's precipitation falling as snow
		CLIMATE_ARIDITY, // precipitation over potential evapotranspiration
		CLIMATE_SHORTWAVE, // W/m2, mean over the year
		CLIMATE_SHORTWAVE_WINTER, // W/m2, mean over the three winter months
		CLIMATE_SKY_VIEW, // 0 to 1
		CLIMATE_MAX,
	};

private:
	float size = 256.0f;
	int resolution = 256;
	NodePath height_source;
	uint32_t ground_collision_mask = 1;
	TypedArray<NodePath> water_sources;
	NodePath geology_source;
	bool baked_geology = false;
	float flow_exponent = 1.1f;
	bool bake_on_ready = true;
	bool publish_shader_globals = true;

	int baked_resolution = 0;
	Vector2 baked_origin; // World XZ of the map's corner.
	float baked_cell = 1.0f;
	LocalVector<float> channels[CHANNEL_MAX];
	Ref<Image> data_image;
	Ref<Image> water_image;
	Ref<ImageTexture> data_texture;
	Ref<ImageTexture> water_texture;
	double bake_msec = 0.0;
	bool bake_queued = false;
	bool bake_queued_call = false; // _queued_bake is deferred (not yet called)
	uint64_t bake_serial = 0; // counts bakes; a queued bake skips when a bake ran since it was queued
	uint64_t queued_serial = 0;
	ObjectID followed_generator; // bake_on_ready: a TerrainGenerator3D height source is baked again each time it generates
	void _on_generator_generated();
	// After a generator's touch-ups the heights and geology are read again only over what they changed (world XZ);
	// the rest comes from the last bake's reads (kept for that) when the map and its source are the same.
	Rect2 bake_area;
	bool bake_area_all = true;
	Rect2 last_rect;
	int last_n = 0;
	ObjectID last_source;
	LocalVector<float> last_h;
	Error _bake(const Rect2 &p_area, bool p_async);
	// A bake whose arrays are computed on a worker (_bake_compute), applied on the main thread when done.
	struct BakeWork {
		int n = 0;
		float cell = 1.0f;
		Rect2 rect;
		float flow_exponent = 1.1f;
		uint64_t t0 = 0;
		bool geology = false;
		LocalVector<float> h;
		LocalVector<float> surface;
		LocalVector<float> ch[CHANNEL_MAX];
		Vector<uint8_t> d0;
		Vector<uint8_t> d1;
	};
	void *bake_work = nullptr; // BakeWork under way
	WorkerThreadPool::TaskID bake_task = WorkerThreadPool::INVALID_TASK_ID;
	static void _bake_compute(void *p_work);
	void _bake_apply(void *p_work);
	void _bake_wait(bool p_apply);
	void _bake_poll();

	Ref<ClimateRecipe> climate_recipe;
	int climate_resolution = 0;
	Vector2 climate_origin;
	float climate_cell = 1.0f;
	LocalVector<float> climate[CLIMATE_MAX];
	LocalVector<float> climate_sx; // 16 per cell, wind from 0, 22.5, ... degrees clockwise from north
	Ref<Image> climate_image;
	Ref<ImageTexture> climate_texture;
	double climate_msec = 0.0;

	bool _sample_heights(const Rect2 &p_rect, int p_n, LocalVector<float> &r_h, LocalVector<uint8_t> &r_valid);
	void _sample_water(const Rect2 &p_rect, int p_n, const LocalVector<float> &p_h, LocalVector<float> &r_surface);
	float _sample_climate(const float *p_data, int p_stride, int p_offset, const Vector3 &p_global_position) const;
	void _publish_globals();
	float _sample(Channel p_channel, const Vector3 &p_global_position) const;
	void _queued_bake();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_size(float p_size);
	float get_size() const { return size; }
	void set_resolution(int p_resolution);
	int get_resolution() const { return resolution; }
	void set_height_source(const NodePath &p_path);
	NodePath get_height_source() const { return height_source; }
	void set_ground_collision_mask(uint32_t p_mask);
	uint32_t get_ground_collision_mask() const { return ground_collision_mask; }
	void set_geology_source(const NodePath &p_path) { geology_source = p_path; }
	NodePath get_geology_source() const { return geology_source; }
	bool has_geology() const { return baked_geology; }
	float get_spray_at(const Vector3 &p_pos) const;
	void set_water_sources(const TypedArray<NodePath> &p_sources);
	TypedArray<NodePath> get_water_sources() const { return water_sources; }
	void set_flow_exponent(float p_exponent);
	float get_flow_exponent() const { return flow_exponent; }
	void set_bake_on_ready(bool p_enable);
	bool is_bake_on_ready() const { return bake_on_ready; }
	void set_publish_shader_globals(bool p_enable);
	bool is_publishing_shader_globals() const { return publish_shader_globals; }

	Error bake();
	void queue_bake();
	bool is_baked() const { return baked_resolution > 0; }
	bool is_bake_pending() const { return bake_queued || bake_work != nullptr; } // a bake queued or on a worker
	double get_bake_time_msec() const { return bake_msec; }
	Rect2 get_map_rect() const;

	float get_height_at(const Vector3 &p_global_position) const;
	float get_slope_at(const Vector3 &p_global_position) const;
	float get_aspect_at(const Vector3 &p_global_position) const;
	float get_curvature_at(const Vector3 &p_global_position) const;
	float get_flow_at(const Vector3 &p_global_position) const;
	float get_wetness_at(const Vector3 &p_global_position) const;
	float get_water_depth_at(const Vector3 &p_global_position) const;
	// The water contract (WorldWater): the baked lakes and streams, -INF where dry.
	float contract_water_height_at(const Vector3 &p_position) const override;
	float get_water_distance_at(const Vector3 &p_global_position) const;
	float get_soil_depth_at(const Vector3 &p_global_position) const;
	float get_rock_at(const Vector3 &p_global_position) const;
	float get_talus_at(const Vector3 &p_global_position) const;

	Ref<Texture2D> get_data_texture() const { return data_texture; }
	Ref<Texture2D> get_water_texture() const { return water_texture; }
	Ref<Image> get_channel_image(Channel p_channel) const;

	void set_climate_recipe(const Ref<ClimateRecipe> &p_recipe) { climate_recipe = p_recipe; }
	Ref<ClimateRecipe> get_climate_recipe() const { return climate_recipe; }
	Error bake_climate();
	bool has_climate() const { return climate_resolution > 0; }
	// WorldContracts' climate slot: the baked precipitation over the recipe's regional mean; < 0 outside the climate or
	// with none.
	float contract_precipitation_factor_at(const Vector3 &p_position) const override;
	Rect2 get_climate_rect() const;
	double get_climate_bake_time_msec() const { return climate_msec; }
	float get_temperature_at(const Vector3 &p_global_position, float p_day_of_year = -1.0f) const;
	float get_precipitation_at(const Vector3 &p_global_position) const;
	float get_snow_fraction_at(const Vector3 &p_global_position) const;
	float get_aridity_at(const Vector3 &p_global_position) const;
	float get_shortwave_at(const Vector3 &p_global_position) const;
	float get_winter_shortwave_at(const Vector3 &p_global_position) const;
	float get_sky_view_at(const Vector3 &p_global_position) const;
	float get_sx_at(const Vector3 &p_global_position, float p_wind_from_degrees) const;
	Dictionary get_climate_at(const Vector3 &p_global_position) const;
	Ref<Image> get_climate_image(ClimateChannel p_channel) const;
	Ref<Texture2D> get_climate_texture() const { return climate_texture; }

	static String get_shader_code();
	static String get_climate_shader_code();
};

VARIANT_ENUM_CAST(TerrainDataMap3D::Channel);
VARIANT_ENUM_CAST(TerrainDataMap3D::ClimateChannel);
