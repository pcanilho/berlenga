/**************************************************************************/
/*  weather_map_3d.h                                                      */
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

#include "weather_clouds.h"
#include "weather_contact_wetness.h"
#include "weather_lake_effect.h"
#include "weather_mountain_waves.h"
#include "weather_season.h"
#include "weather_shelter.h"
#include "weather_terrain_wind.h"

#include "core/io/image.h"
#include "core/object/object_id.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/spin_lock.h"
#include "core/templates/hash_map.h"
#include "core/templates/pair.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/shader_replacement.h"

#include "modules/world/world_contracts.h"

#include <atomic>
#include <initializer_list>

// One weather state for a region of the world, after Guerrilla's Nubis weather map
// (Schneider 2015): a square of cells that follows the camera and holds, per cell, the
// mean wind at 10 m, cloud cover and type, rain rate, and the water that rain has left
// on surfaces (a film, then puddles). Everything that reacts to weather reads it: shaders
// through global uniforms, scripts and nodes through get_*_at(). See docs/ideas/weather.md.
class DirectionalLight3D;
class Environment;
class FogMaterial;
class FogVolume;

class WeatherSkyMaterial;

bool weather_reference_paths();

class WeatherMap3D : public Node3D, public WorldWeatherProvider {
	GDCLASS(WeatherMap3D, Node3D);

public:
	// Gust components: Kaimal-weighted plane waves drifting with the mean wind (Taylor's
	// frozen turbulence). GUSTS_PER_AXIS each for the along-wind, cross-wind and vertical
	// parts; the same numbers go to shaders as the weather_gusts texture.
	static constexpr int GUSTS_PER_AXIS = 8;
	static constexpr int GUST_COUNT = GUSTS_PER_AXIS * 3;

	struct Storm {
		int id = 0;
		Vector2 position; // world x, z (m)
		float radius = 1500.0f; // rain core radius (m)
		float rain_rate = 30.0f; // peak, mm/h
		float cloud_cover = 1.0f;
		float outflow = 10.0f; // peak downburst outflow speed (m/s)
		float lifetime = 3600.0f; // weather seconds; <= 0 lasts until removed
		float age = 0.0f;
		// A fire cloud (pyrocumulus) over a fire's plume (WorldFire.plumes): eased in and out by fade, held over the
		// plume while it burns.
		bool fire = false;
		float fade = 1.0f;
		float cloud_base = 0.0f; // m, its own cloud base (a fire cloud's plume LCL); <= 0: cloud_base_height
		float fade_target = 0.0f;
		// A cumulus over a ridge where the day's upslope winds meet (upslope_winds): eased by fade like a fire cloud,
		// no rain or lightning.
		bool ridge = false;
		// How far it has gone deep (0 to 1): a cumulonimbus with its tower, anvil and cirrus shield. A ridge cumulus
		// never does; a fire cloud once it becomes a pyrocumulonimbus; storms added with add_storm() are.
		float deep = 1.0f;
		// The cloud type it raises the sky to round it: a cumulonimbus 0.9; a shower's cumulus congestus 0.8 (add_shower).
		float type = 0.9f;
	};

private:
	struct Gust {
		Vector2 k; // wave vector in the wind frame (along, across), rad/m
		float amplitude = 0.0f; // per unit sigma
		double phase = 0.0;
	};

	// Settings.
	float extent = 4096.0f;
	int resolution = 128;
	NodePath follow_target;
	float update_rate = 4.0f;
	float time_scale = 1.0f;
	float transition_time = 600.0f;
	float ground_height = 0.0f;

	float wind_speed = 5.0f; // m/s at 10 m
	Vector2 wind_direction = Vector2(1, 0); // the way the wind blows toward (x, z)
	float roughness_length = 0.03f; // z0, m, of the bare ground
	float cur_roughness = 0.03f; // z0 now: the ground's, or the snow's where it buries it
	bool snow_roughness_enabled = true;
	void _update_roughness();
	float gust_intensity = 1.0f; // scale on the log-law turbulence intensity
	float cloud_cover = 0.4f;
	float cloud_type = 0.3f;
	float cloud_variation = 0.35f;
	float cloud_scale = 6000.0f; // m, size of the cloud cover noise
	float rain_rate = 0.0f; // mm/h
	float temperature = 15.0f; // C
	// The air through the day and the year (docs/ideas/world-links.md, link 1).
	bool air_follows_climate = true; // with a climate: the day's mean from it plus season_anomaly
	bool air_daily_cycle = true; // with a SkyClock: cooler nights, warmer afternoons (Parton and Logan 1981)
	float daily_temperature_range = 10.0f; // K, clear calm day; clouds and rain narrow it
	bool sun_drying = true; // the sun's net radiation in the evaporation (Penman-Monteith)
	bool fire_clouds = true; // fire plumes that reach the condensation level make clouds (pyrocumulus)
	// Smoke from fires (WorldFire.smoke_sources) as a layer carried by the wind aloft (weather_smoke.cpp): g/m2 of
	// particulate in the column over each cell.
	bool smoke_haze = true;
	float smoke_lifetime = 3.0f * 86400.0f; // s of weather time, dilution out of the layer in dry weather
	bool smoke_washout = true; // rain and snow wash it out (WorldWeather::washout_rate)
	Vector<float> cell_smoke;
	Vector<float> cell_smoke_low; // g/m2 of the column held under a cold pool's lid (smoke_in_pools), part of cell_smoke
	// MINERAL DUST (weather_dust.cpp; docs/ideas/sand.md, "Haboob dust walls"): raised by strong dry wind over loose
	// ground (the storms' outflow makes haboobs), its own field beside the smoke: it rides the wind near the ground,
	// settles out and washes out as a coarse aerosol.
	bool dust_storms = true;
	float dust_source_share = 0.0f; // loose, dry, open ground's share where no ground producer answers
	float dust_clay = 8.0f; // % clay in the soil (sets the dust's share of the saltation flux)
	float dust_layer_depth = 1500.0f; // m, the dust's mixed depth
	float dust_emission_scale = 1.0f;
	Vector<float> cell_dust; // g/m2 in the column
	Vector<float> cell_dust_head; // 0..1, the front's leading edge (the density current's raised nose)
	Ref<Image> dust_image;
	Ref<ImageTexture> dust_texture;
	bool dust_global_added = false;
	void _dust_step(double p_weather_dt);
	void _dust_shift(Vector2i p_delta);
	void _dust_upload();
	float _dust_loose_at(const Vector3 &p_position) const;
	bool smoke_in_pools = true;
	float _pool_share(int p_cell) const;
	void _smoke_pool_step(float p_dt);
	void _smoke_step(double p_weather_dt);
	void _smoke_shift(Vector2i p_delta);
	float _smoke_sigma() const; // extinction (1/m) of the smoke and dust near the ground where the map follows
	float _dust_sigma() const; // the dust's share of it (dust_storms)
	bool dew_and_frost = true; // clear calm nights: dew, and hoarfrost below freezing (Monteith 1957)
	// Season (weather_season.h): the date from a SkyClock, or season_day; the climate from a ClimateRecipe.
	NodePath sky_clock;
	int season_day = 135; // day of the year without a SkyClock (15 May)
	Ref<Resource> climate;
	float season_anomaly = 0.0f; // K: the live air against the climate, over about a month
	bool season_cached = false;
	int season_cache_day = 0;
	float season_cache_anomaly = 0.0f;
	WeatherSeason::State season_cache;
	// _season_state_at()'s answers: x the height in whole metres, y the day of the year.
	mutable Mutex season_heights_mutex;
	mutable HashMap<Vector2i, WeatherSeason::State> season_heights;
	mutable WeatherSeason::Climate season_heights_climate;
	mutable float season_heights_anomaly = 0.0f;
	WeatherSeason::State _season_state_at(float p_height, int p_day) const;
	const WeatherSeason::State &_season_now(); // today's at ground_height, worked out once a day
	Vector4 climate_published; // weather_climate as last set (_publish_season_global)
	Vector4 july_published; // weather_climate_july as last set (_publish_season_global)
	void _publish_season_global();
	// Relative, 0..1. The default air (15 C, 45 %) lifts a cloud base to 1.48 km (Espy's 125 m per kelvin of dew point
	// depression), the default cloud_base_height: a fair-weather afternoon (docs/ideas/weather-parameters.md).
	float humidity = 0.45f;
	float surface_storage = 0.5f; // mm a surface holds before water pools
	float puddle_max_depth = 20.0f; // mm
	float puddle_drain_rate = 2.0f; // mm/h
	Ref<Texture2D> painted_map;
	Rect2 painted_map_rect = Rect2(-2048, -2048, 4096, 4096);
	bool publish_shader_globals = true;

	// Cloud layer (docs/ideas/weather.md, step 3).
	float cloud_base_height = 1500.0f; // m
	float cloud_thickness = 1500.0f; // m, of cumulus
	float cloud_density = 1.0f;
	float cloud_shape_scale = 3000.0f; // m, one tile of the shape noise
	// Clouds that form and clear (step 3e).
	bool cloud_evolution = true;
	float cloud_lifetime = 900.0f; // s, turnover of the cover noise's largest octave
	float cloud_churn = 1.5f; // m/s, how fast the cloud shapes change (the shape noise's reads slide apart)
	float cloud_shear = 0.4f; // scale on the wind shear's lean of the cloud tops (0: upright)
	float cloud_size_mix = 1.0f; // large clouds among the small (0: one size)
	float cloud_wind_stretch = 1.0f; // scale on how far a strong wind draws the low cloud out along it (0: never)
	// The high cloud layer (cirrus; docs/ideas/clouds.md). high_cloud_cover is the base the weather drives
	// (humid air thickens it, dry subsiding air thins it, rain on its way brings a sheet ahead of it), kept out
	// of cloud_cover and get_cloud_cover_at: it is optically thin and shades by its own optical depth.
	float high_cloud_cover = 0.25f;
	float high_cloud_height = 8000.0f; // m above y = 0
	float high_cloud_optical_depth = 1.0f; // vertical, at full cover (ice clouds 0.03 to 3)
	Vector2 high_cloud_drift; // m, moved by get_wind_aloft at high_cloud_height
	// The mid cloud layer (altocumulus, altostratus; docs/ideas/clouds.md), the same way: humid air thickens it,
	// dry air thins it, it thickens into a sheet ahead of rain, kept out of cloud_cover and get_cloud_cover_at.
	float mid_cloud_cover = 0.15f;
	float mid_cloud_height = 4500.0f; // m above y = 0, the slab's middle
	float mid_cloud_thickness = 400.0f; // m
	float mid_cloud_optical_depth = 4.0f; // vertical, at full cover (altocumulus about 2 to 10)
	Vector2 mid_cloud_drift; // m, moved by get_wind_aloft at mid_cloud_height
	double cloud_time = 0.0; // s of weather time the clouds have evolved
	NodePath sun_light;
	float cloud_shadow_extent = 6144.0f; // m
	int cloud_shadow_resolution = 256;
	float cloud_shadow_interval = 1.0f; // real seconds between bakes
	bool cloud_sky_occlusion = true; // the clouds dim the surfaces' sky light (the cloud sky map)

	// The eased base state (what the cells see; the settings above are its targets).
	float cur_wind_speed = 5.0f;
	Vector2 cur_wind_direction = Vector2(1, 0);
	float cur_cloud_cover = 0.4f;
	float cur_cloud_type = 0.3f;
	float cur_high_cloud_cover = 0.25f;
	float cur_mid_cloud_cover = 0.15f;
	float cur_rain_rate = 0.0f;
	float cur_temperature = 15.0f;
	float cur_humidity = 0.45f;
	// The air now: the eased mean above plus the day's cycle; its humidity at the mean's dew point.
	float cur_air_temperature = 15.0f;
	float cur_air_humidity = 0.45f;
	float cur_day_max_temperature = 15.0f; // the day's afternoon peak: the mixed layer's air, the cumulus' base
	float cur_sun_sine = 0.0f; // sine of the sun's elevation (0 below the horizon or without a sun)
	// The ground's convective heating, 0 (a still night) to 1 (a clear afternoon); 1 without a clock (_update_air).
	float cur_heating = 1.0f;
	// Low cloud from the weather (docs/ideas/clouds.md round 6): the type eases between stratus or stratocumulus
	// (stable air) and cloud_type (convection), and the base follows the condensation level.
	bool cloud_regime_from_weather = true;
	bool sun_known = false; // a sun light or a sky clock says where the sun is
	float diurnal_cache_day_length = -1.0f;
	float diurnal_cache_mean = 0.5f;
	bool eased_once = false;
	// The editor: the cells laid out once on ready and again when a setting changes (polled twice a second).
	bool editor_preview = true;
	uint32_t editor_stamp = 0;
	double editor_poll = 0.0;
	uint32_t _editor_settings_stamp() const;
	void _editor_refresh();
	// Followers (the sea's lag) watch these: cells refreshed, the base snapped, and weather time skipped
	// by advance().
	uint64_t cells_serial = 0;
	uint64_t snap_cells_serial = 0;
	uint64_t snap_serial = 0;
	double advanced_time = 0.0;

	// Cells, row-major in z then x; the map's corner sits on a whole cell.
	Vector2i origin_cell; // world cell index of cell (0, 0)
	bool origin_valid = false;
	Vector<float> cell_wind; // 2 per cell, mean wind at 10 m (m/s)
	Vector<float> cell_cover;
	Vector<float> cell_type;
	Vector<float> cell_rain; // mm/h
	Vector<float> cell_film; // mm
	Vector<float> cell_puddle; // mm
	Vector<float> cell_frost; // mm of water as hoarfrost on exposed surfaces
	Vector<float> cell_cooling; // K, the exposed surface's temperature less the air's (radiative cooling, sun warming)
	// Water reaching the ground where another node takes the precipitation (a snowpack's runoff), mm/h;
	// negative where none does, so the cell's own rain reaches the ground.
	Vector<float> cell_inflow;
	struct WaterSource {
		ObjectID owner;
		Vector<float> rates; // mm/h, row-major in z then x
		int resolution = 0;
		Rect2 rect;
	};
	LocalVector<WaterSource> water_sources;
	Ref<Image> painted_image;

	Vector<Storm> storms;
	// WIND VORTICES (docs/world-contracts.md, "Wind vortices"): dust devils and lee whirls their owners place and move;
	// get_wind_at adds a Rankine field round each (Tratt et al. 2003). Readers take a reference first: copy-on-write,
	// so readers on other threads see a whole list.
	struct Vortex {
		int id = 0;
		Vector3 position; // the foot, on the ground (m)
		float radius = 3.0f; // core radius R (m)
		float swirl = 10.0f; // peak tangential speed at R (m/s)
		float updraft = 3.0f; // peak core updraft (m/s)
		float spin = 1.0f; // +1 anticlockwise from above, -1 clockwise
	};
	Vector<Vortex> vortices;
	int next_vortex_id = 1;
	bool vortices_unpublished = false; // changed while this map was not the active one
	Vector3 _vortex_wind_at(const Vector3 &p_position, float p_height) const;
	void _publish_vortices();
	int next_storm_id = 1;
	// GUST FRONTS (docs/ideas/gust-fronts.md): travelling fronts an owner sends across the map (a squall's outflow, a
	// train's slipstream); get_wind_at adds each where it has reached. Copy-on-write like the vortices.
	struct GustFront {
		int id = 0;
		Vector3 origin; // where the front starts (m)
		Vector2 direction = Vector2(1, 0); // the way it runs and blows (x, z), unit
		float peak = 10.0f; // m/s along direction at 10 m above the ground (or at the profile's nose if shallower)
		float half_width = 2000.0f; // m, standard deviation of its strength across its path
		float reach = 10000.0f; // m it runs before it has spread out
		float speed = 15.0f; // m/s, the front's own speed
		float rise = 60.0f; // s from the leading edge to the peak
		float decay = 130.0f; // s, e-folding time after the peak
		float depth = 400.0f; // m, Wood et al.'s delta: the height where the speed above the nose is half
		double t0 = 0.0; // gust_front_clock when added
	};
	Vector<GustFront> gust_fronts;
	int next_gust_front_id = 1;
	double gust_front_clock = 0.0; // s of real (physics) time, unscaled by time_scale
	bool gust_fronts_published = false; // the shader globals hold a live front
	Vector3 _gust_front_wind_at(const Vector3 &p_position, float p_height) const;
	void _step_gust_fronts(double p_dt);
	void _publish_gust_fronts();

	struct CellPass {
		float dt_h = 0.0f;
		float to_2m = 1.0f;
		Vector2 base_wind;
		float cover_gate = 1.0f;
		bool painted = false;
		float *wind = nullptr;
		float *cover = nullptr;
		float *type = nullptr;
		float *rain = nullptr;
		float *film = nullptr;
		const float *inflow = nullptr;
		const float *fog_drip = nullptr; // mm/h off the canopy, from the last canopy step
		const float *spray = nullptr; // mm/h of sea spray settling, from the last spray step
		const float *oro = nullptr; // the climate's precipitation factor per cell (orographic_rain)
		const float *height = nullptr; // m, the terrain per cell, for the phase at its height
		const float *pool = nullptr; // C, the cold air pool's deficit per cell (cold_pools)
		const float *foehn = nullptr; // 3 per cell (foehn_winds): z the cloud gap
		float rain_fraction = 1.0f;
		float *puddle = nullptr;
		float *frost = nullptr;
		float *cooling = nullptr;
		bool dew = false;
		const WorldFire *fire = nullptr; // with a fire producer only
		// The sun on wet surfaces (sun_drying): clear-sky shortwave on level ground (W/m2), the cloud shadow
		// when one is baked, the air the evaporation sees.
		bool sun = false;
		float shortwave_clear = 0.0f;
		bool use_shadow = false;
		Vector2 shadow_corner;
		float air_temperature = 15.0f;
		float air_humidity = 0.45f;
		float dew_point = 0.0f; // C, get_air_dew_point()
		WeatherClouds::CoverNoiseFrame cover_noise; // the cover noise's constants for this pass
	};
	CellPass cell_pass;

	Gust gusts[GUST_COUNT];
	struct GustLanes { // the same waves, an array of each number, for _gust_at()
		float along[GUST_COUNT];
		float across[GUST_COUNT];
		float amplitude[GUST_COUNT];
		float phase[GUST_COUNT];
	};
	GustLanes gust_lanes = {};
	void _fill_gust_lanes();
	float gust_sigma_scale = 1.0f; // turbulence intensity of the base wind, for shaders
	double weather_time = 0.0;
	double update_accum = 0.0; // weather seconds since the last cell update
	double update_clock = -0.11; // real seconds since it; starts off the beat of the ground's half-second steps
	Vector2 cloud_drift; // m, how far the cloud noise has drifted

	Ref<Image> wind_image;
	Ref<Image> state_image;
	Ref<Image> frost_image;
	Ref<ImageTexture> frost_texture;
	Ref<Image> gust_image;
	Ref<ImageTexture> wind_texture;
	Ref<ImageTexture> state_texture;
	Ref<ImageTexture> gust_texture;
	bool globals_added = false;

	// The cumulus cells under one bake (WeatherClouds::CellTable), drawn by the first of its rows to run.
	struct CloudCells {
		WeatherClouds::CellTable table;
		BinaryMutex mutex;
		SafeFlag drawn;
	};

	// The cloud shadow: the sun's transmittance through the base shape over a square in the light's plane,
	// baked on the worker threads and handed to the sun as its projector.
	struct ShadowBake {
		WeatherClouds::State state;
		Vector3 axis_u; // the light's +X
		Vector3 axis_v; // the light's -Y
		Vector3 to_sun; // the light's +Z
		Vector2 corner; // m, in the light's plane
		float texel = 32.0f;
		int resolution = 256;
		int steps = 12;
		bool sky = false; // the sky's map: the beam exp(-tau) in red, the diffuse transmission in green, linear
		Vector<float> transmittance;
		Vector<uint8_t> bytes;
		float *transmittance_w = nullptr; // taken on the main thread, so the rows never copy on write
		uint8_t *bytes_w = nullptr;
		CloudCells cells;
		void draw_cells();
		void row(uint32_t p_row, void *);
	};
	ShadowBake *shadow_bake = nullptr; // in flight
	WorkerThreadPool::GroupID shadow_task = WorkerThreadPool::INVALID_TASK_ID;
	double shadow_timer = 0.0;
	// The last finished bake: its frame, the drift it saw, and what the CPU samples.
	Vector3 shadow_axis_u;
	Vector3 shadow_axis_v;
	Vector2 shadow_corner;
	Vector2 shadow_drift;
	float shadow_size = 0.0f;
	int shadow_res = 0;
	Vector<float> shadow_values;
	Ref<Image> shadow_image;
	Ref<ImageTexture> shadow_texture;
	ObjectID shadow_light; // the light we gave our projector to
	// The sky's cloud shadow (its shafts across the sky): the same bake over a square kSkyShadowExtent wide,
	// coarser, read by WeatherSkyMaterial along its view rays (Unreal's cloud shadow map on the atmosphere).
	static constexpr float kSkyShadowExtent = 40960.0f; // m
	static constexpr int kSkyShadowResolution = 256;
	ShadowBake *sky_shadow_bake = nullptr;
	WorkerThreadPool::GroupID sky_shadow_task = WorkerThreadPool::INVALID_TASK_ID;
	double sky_shadow_timer = 1e9; // the first bake on the first tick
	Vector3 sky_shadow_axis_u;
	Vector3 sky_shadow_axis_v;
	Vector2 sky_shadow_corner;
	Vector2 sky_shadow_drift;
	Ref<ImageTexture> sky_shadow_texture;
	void _start_sky_shadow_bake();
	const DirectionalLight3D *_sky_sun() const;
	mutable ObjectID sky_sun_found; // the light _sky_sun() found in the scene
	mutable uint64_t sky_sun_searched = 0; // when it last looked (ms), 0 never
	void _finish_sky_shadow_bake(bool p_discard);
	void _apply_sky_shadow();
	// The clouds' light grid (Nubis Cubed, Schneider 2023): the optical depth toward the sun from every voxel
	// of a box round the camera, baked in the background like the shadows. The sky's light march reads it
	// 512 m along its path in place of its coarse steps from there, and it reaches the whole way out of the
	// layer, so clouds shade each other over kilometres at a low sun. Baked a level a frame from the top down:
	// each voxel marches only to the level above and adds that level's value where its path meets it.
	static constexpr float kLightGridExtent = 32768.0f; // m across
	static constexpr int kLightGridResolution = 128; // texels across
	static constexpr int kLightGridLevels = 32; // texels up, base_min to top_max
	struct LightGridBake {
		WeatherClouds::State state;
		Vector3 to_sun;
		Vector2 corner; // m, world x, z
		float texel = 256.0f;
		float y0 = 0.0f;
		float y1 = 1.0f;
		int level = -1; // the level being baked, from the top down; kPostLevel in the last stage; -1 when none
		Vector<float> tau; // x fastest, then z, then level
		float *tau_w = nullptr;
		// How much of each texel is sunlit cloud (its opacity across a texel times the sun reaching it), which the
		// texture blurs into the light the clouds round a point bounce onto it.
		Vector<float> lit;
		float *lit_w = nullptr;
		// The cloud sky map's inputs: each voxel's extinction (as tau), and per column the thin sheets' and wave
		// clouds' optical depth straight up and its first moment in height (baked with the bottom level).
		Vector<float> sigma;
		float *sigma_w = nullptr;
		Vector<float> sheets; // tau, tau * height, per column
		float *sheets_w = nullptr;
		float ground_y = 0.0f; // the height the sky visibility is for (the followed point's)
		// The empty-space grid's input (docs/ideas/clouds.md, sky cost): 1 where the cloud's base shape is positive
		// at the voxel's centre or a corner of its lower face, at the bake's evolve or at state_ahead's (the clouds
		// the grid must still bound when it is last read).
		Vector<uint8_t> occupied;
		uint8_t *occupied_w = nullptr;
		WeatherClouds::State state_ahead;
		bool evolving = false;
		CloudCells cells;
		CloudCells cells_ahead;
		void draw_cells();
		bool occupied_at(const Vector3 &p_pos) const;
		float above(int p_level, float p_x, float p_z) const;
		void row(uint32_t p_row, void *);
		// The last stage, on the pool after the bottom level: the light grid's filtered levels, the empty-space
		// grid's and the cloud sky map, which the main thread then only uploads (WeatherMap3D._publish_light_grid()).
		static constexpr int kPostLevel = -2; // level while the last stage runs
		enum PostPart {
			POST_GRID,
			POST_SKIP,
			POST_SKY,
			POST_COUNT,
		};
		Vector<Ref<Image>> out_grid;
		Vector<Ref<Image>> out_skip;
		Ref<Image> out_sky;
		void build_grid();
		void build_skip();
		void build_sky();
		void post(uint32_t p_part, void *);
		void clear_outputs();
	};
	LightGridBake *light_grid_bake = nullptr;
	WorkerThreadPool::GroupID light_grid_task = WorkerThreadPool::INVALID_TASK_ID;
	double light_grid_timer = 1e9; // the first bake on the first tick
	Vector2 light_grid_corner;
	Vector2 light_grid_drift;
	float light_grid_y0 = 0.0f;
	float light_grid_y1 = 1.0f;
	Ref<ImageTexture3D> light_grid_texture;
	// The bake before, fading out over kLightGridFade seconds after each swap (its corner and drift as it was baked),
	// and the weight it still has. Two textures take turns, so the one fading is never the one rewritten.
	Ref<ImageTexture3D> light_grid_prev_texture;
	Vector2 light_grid_prev_corner;
	Vector2 light_grid_prev_drift;
	float light_grid_fade = 0.0f;
	static constexpr float kLightGridFade = 1.0f; // s
	// The empty-space grid over the light grid's box (Nubis Cubed's signed distance march, Schneider 2022 and 2023;
	// Unreal's empty-space skipping): per voxel the distance (m) a view step may jump from anywhere in it without
	// meeting cloud, and the evolve span it bounds the clouds over (the sky skips nothing outside it).
	Ref<ImageTexture3D> skip_grid_texture;
	Vector2 skip_grid_span;
	static constexpr float kSkipGridWindow = 30.0f; // s of the clouds' evolution each grid bounds, past its bake
	// The clouds' sky visibility (WeatherMap3D::LightGridBake::build_sky()), over the light grid's box: published as
	// weather_cloud_sky_map and weather_cloud_sky_rect for the surfaces' sky light, raster and path traced.
	Ref<ImageTexture> cloud_sky_texture;
	float cloud_sky_ground_y = 0.0f;
	void _start_light_grid_bake();
	void _launch_light_grid_level();
	void _step_light_grid_bake();
	void _finish_light_grid_bake(bool p_discard);
	void _launch_light_grid_post();
	void _publish_light_grid();
	void _apply_light_grid();
	// The cover map (WeatherSkyMaterial's cloud_cover_map; docs/ideas/clouds.md, sky cost): the two cover noises the
	// cumulus reads at every march sample and every light sample (wc_cover_type, 16 value noises), baked on a 2D grid
	// round the camera, as Nubis reads its weather map from a texture and Unreal's clouds a top-down conservative
	// density. Baked in the drifting frame, where the noises stand still but for their evolution: the cover channel
	// on the stretched frame (wind_stretch), the cluster channel unstretched. Two bakes a few seconds of evolution
	// apart, blended in time; outside them, or when the clouds outrun the bakes, the sky computes the noise itself.
	struct CoverMapBake {
		WeatherClouds::CoverNoiseFrame cover_frame;
		WeatherClouds::CoverNoiseFrame cluster_frame;
		Vector2 corner_v; // m, the stretched drifting frame (the cover channel)
		Vector2 corner_u; // m, the drifting frame (the cluster channel)
		float texel = 1.0f;
		Vector<float> data; // RG per texel, x fastest
		Vector<uint8_t> bytes; // the same, for the texture
		float *data_w = nullptr;
		uint8_t *bytes_w = nullptr;
		SafeNumeric<uint32_t> rows_left;
		Ref<ImageTexture> texture; // made by the worker of the last row
		void row(uint32_t p_row, void *);
	};
	struct CoverMap {
		Ref<ImageTexture> texture;
		Vector2 corner_v;
		Vector2 corner_u;
		float evolve = 0.0f;
		Vector2 scales; // the cover and cluster noises' scales it was baked at
		Vector<float> data; // the bake's RG texels, for the CPU's clouds (WeatherClouds::State::cover_map_a/b)
		bool valid = false;
	};
	static constexpr int kCoverMapResolution = 1024; // texels across
	static constexpr float kCoverMapTexel = 60.0f; // m
	static constexpr float kCoverMapLead = 3.0f; // s of evolution between bakes
	CoverMapBake *cover_map_bake = nullptr;
	WorkerThreadPool::GroupID cover_map_task = WorkerThreadPool::INVALID_TASK_ID;
	uint64_t cover_map_begun = 0; // ticks (us)
	int cover_map_workers = 1; // for a bake ahead of the sky, more only where one takes over half the lead
	CoverMap cover_map_baking; // the bake running
	CoverMap cover_map_pending; // a finished bake ahead of the sky's evolve
	CoverMap cover_maps[2]; // the older bake, then the newer
	void _step_cover_map();
	void _start_cover_map_bake(float p_evolve, bool p_ahead);
	void _finish_cover_map_bake(bool p_discard);
	void _apply_cover_map(const Ref<WeatherSkyMaterial> &p_sky);
	// The ground's albedo round the camera (WorldGround.albedo_at) into the sky's lower hemisphere, once a second,
	// eased over 3 s.
	void _apply_near_ground(float p_dt);
	float near_ground_timer = 1.0f;
	Color near_ground_albedo;
	bool near_ground_valid = false;
	int near_ground_point = -1; // the next point of the reading under way, -1: none
	float near_ground_waited = 0.0f; // s between this reading's start and the last one's
	Vector3 near_ground_centre;
	Color near_ground_sum; // rgb: the colours by weight, a: the weights

	// Wind near the ground: canopy and obstacle shelter on a fine square, and gust patches.
	WeatherShelter shelter;
	// Wind over terrain (docs/ideas/wind.md): ground heights from terrain_source (a node with
	// get_height(position) or Terrain3D's get_data()), else the first TerrainDeformer3D, Landscape3D,
	// TerrainGenerator3D or Terrain3D in the scene, else rays on terrain_collision_mask.
	WeatherTerrainWind terrain_wind;
	// Mountain waves and their wave clouds (lenticulars; docs/ideas/clouds.md): a 51 km square of the same terrain.
	WeatherMountainWaves mountain_waves;
	bool wave_clouds = true;
	Vector4 wave_slab_now; // m, where wave cloud can form (wave_slab(); each pair empty when y <= x)
	float wave_slab_timer = 0.0f;
	Ref<ImageTexture> wave_texture;
	// Lake-effect snow (WeatherLakeEffect; docs/ideas/clouds.md): the fetch over the water round the camera, and
	// what the air over it makes of it now (lake_effect_at()'s params).
	WeatherLakeEffect lake_effect;
	bool lake_effect_snow = true;
	// Sea and lake breezes: from the lake-effect square's water (2 km cells), blurred over about 10 km: per cell the
	// way onshore (x, z, unit) and the breeze's reach (0..1); the breeze's speed now (m/s, + onshore by day).
	bool sea_breezes = true;
	float breeze_speed = 0.0f;
	Vector<float> breeze_field;
	Vector2 breeze_corner;
	float breeze_cell = 0.0f;
	int breeze_n = 0;
	void _derive_breeze();
	void _update_breeze(float p_dt_h);
	Vector2 _breeze_at(Vector2 p_xz) const;
	Vector4 lake_params_now;
	float lake_timer = 0.0f;
	Ref<ImageTexture> lake_texture;
	float water_temperature_set = -100.0f; // C; below -99: from the climate or the air
	float boundary_layer_height = 1000.0f; // m, with no sun to drive it (or boundary_layer_diurnal off)
	bool boundary_layer_diurnal = true;
	float cur_boundary_layer = 1000.0f; // m, the mixed layer's depth now
	float cur_surface_heat_flux = 0.0f; // W/m2, sensible, at the followed point
	void _update_boundary_layer(double p_weather_dt);
	float wind_shear_aloft = 1.5f; // m/s per km above the boundary layer
	bool terrain_wind_enabled = true;
	NodePath terrain_source;
	uint32_t terrain_collision_mask = 1;
	ObjectID terrain_height_object; // what answers get_height for the square being sampled
	bool terrain_height_by_data = false; // Terrain3D: get_data().get_height()
	RID terrain_global_rid;
	bool shelter_enabled = true;
	Ref<Texture2D> canopy_map;
	float gust_patch_size = 6.0f; // m
	float gust_patch_strength = 0.35f; // standard deviation of the patches over the mean wind
	Vector2 patch_drift; // m, how far the patches have travelled (wrapped to their period)
	float eddy_size = 4.0f; // m
	float eddy_strength = 1.0f; // scale on the eddies' measured share of sigma_u (get_eddy_share())
	float eddy_share = 0.3f;
	Vector3 eddy_drift; // m along x and z, and the lattice's scroll in y (its evolution), wrapped to the noise's period
	bool shelter_global_added = false;

	// Wet where water has been (weather_contact_wetness.h).
	bool contact_wetness_enabled = true;
	int contact_wetness_resolution = 512;
	float contact_wetness_size = 64.0f; // m
	float contact_wetness_dry_time = 600.0f; // s, at 20 C, half humidity, light wind
	WeatherContactWetness contact;
	double contact_accum = 0.0;
	bool contact_global_added = false;
	void _update_contact(double p_weather_dt);
	// Wet tracks (weather_tracks.cpp): bodies coming out of water, mud or puddles carry water on their feet or tyres,
	// leaving prints that each take a share of it, and drip for a while; the contact square dries them.
	bool wet_tracks = true;
	struct TrackBody {
		Vector3 last_print;
		float load = 0.0f; // 0..1, the water on the feet or tread
		float drip = 0.0f; // 0..1, the water running off the body
		float mud = 0.0f; // m, the clay film on the feet or tread
		float drip_timer = 0.0f;
		bool left = false; // the next print's side
		bool seen = false;
		// Whether the body lays its own mud (a vehicle, GroundLegMud3D feet), kept per child count: the class checks
		// walk the class tree by name, every body every frame.
		int own_mud_children = -1;
		bool own_mud = false;
	};
	HashMap<ObjectID, TrackBody> track_bodies;
	struct CloudLight {
		Vector3 position;
		Color color;
		float energy = 0.0f;
		float reach = 1.0f;
	};
	struct CloudEffector {
		Vector3 position; // where placed, less the drift then (it rides with the clouds)
		float radius = 1.0f;
		float strength = 0.0f;
	};
	HashMap<int, CloudLight> cloud_lights;
	HashMap<int, CloudEffector> cloud_effectors;
	int cloud_light_next = 1;
	LocalVector<CloudLight> fire_cloud_lights; // the fires' own (WorldFire plumes), rebuilt each fire update
	LocalVector<CloudLight> flash_cloud_lights; // lightning's, listed only (the sky draws flashes at full resolution)
	// Towns lighting the clouds and the night air from below (add_town_light; docs/ideas/skyglow.md).
	struct TownLight {
		Vector3 position; // the town's centre on the ground
		float radius = 1000.0f;
		float lumens = 1.0e7f;
		float temperature = 2100.0f; // K, the lamps' correlated colour temperature
	};
	HashMap<int, TownLight> town_lights;
	int town_light_next = 1;
	float town_ground_reflectance = 0.15f;
	float town_direct_share = 0.1f;
	int cloud_effector_next = 1;
	uint32_t track_seed = 0x9e3779b9u;
	void _tracks_step(float p_real_dt);
	static void _bind_tracks_methods();

	static WeatherMap3D *active;

	// Haze from falling and blowing precipitation (docs/ideas/weather.md, "Precipitation haze").
	struct HazeSource {
		ObjectID source;
		float sigma = 0.0f; // extinction, 1/m
		float height_scale = 0.0f; // m; <= 0: the same at every height
		float albedo = 0.95f;
		Vector3 centre;
		float radius = 0.0f; // m; <= 0: everywhere
		float fall_speed = 0.0f; // m/s of the falling precipitation; > 0 (with no height scale): drawn in curtains
		FogVolume *volume = nullptr;
		Ref<FogMaterial> material;
		// A local layer near the ground (radius and height scale > 0) follows the terrain: the ground's height on a
		// grid over its area (WorldGround.height_at), drawn by a fog shader streaked and drifting with the wind.
		Ref<ShaderMaterial> follow_material;
		Ref<ImageTexture> ground_texture;
		LocalVector<float> ground;
		Vector2 ground_origin;
		float ground_step = 0.0f;
		float ground_min = 0.0f;
		float ground_max = 0.0f;
		Vector3 drift;
	};
	static constexpr int HAZE_GROUND_N = 64;
	void _bake_haze_ground(HazeSource &p_source);
	float _haze_ground_at(const HazeSource &p_source, const Vector3 &p_position) const;
	void _apply_follow_layer(HazeSource &p_source, float p_dt);
	LocalVector<HazeSource> haze_sources;
	bool aerosol_haze = true;
	float haze_visibility = 40.0f; // km, dry air (relative humidity 0)
	float haze_height = 1200.0f; // m, the aerosol's scale height (the boundary layer)
	float applied_aerosol = -1.0f;
	void _update_aerosol();
	Vector2 applied_sky_aerosol = Vector2(-1.0f, -1.0f); // extinction and froxel reach last given to the sky
	// Under path tracing the aerosol is a traced medium instead of a froxel layer (godrays stage 3).
	bool traced_haze = true;
	bool far_layers = true;
	Vector4 applied_traced_haze = Vector4(-1.0f, 0.0f, 0.0f, 0.0f);
	float applied_traced_reach = -1.0f;
	void _apply_traced_haze(const Vector4 &p_medium, float p_reach);
	void _apply_sky_aerosol(float p_extinction, float p_from);
	bool drive_environment_fog = true;
	struct FogBase {
		bool saved = false;
		bool fog_enabled = false;
		float fog_density = 0.0f;
		float aerial_perspective = 0.0f;
		bool volumetric_enabled = false;
		float volumetric_density = 0.0f;
		float volumetric_length = 64.0f;
		float volumetric_ambient_inject = 0.0f;
		float volumetric_anisotropy = 0.2f;
		bool volumetric_ground_ambient = false;
		float height = 0.0f;
		float height_density = 0.0f;
		float height_falloff = 0.0f;
		float height_start = 0.0f;
	} fog_base;
	Ref<Environment> fog_environment;
	float applied_haze = -1.0f;
	float haze_due = 0.0f; // s, the physics steps the haze layers have not drifted over yet
	// The layers' exponential height fog past the froxels (density at the base, base, falloff, start).
	Vector4 applied_height_fog = Vector4(-1.0f, 0.0f, 0.0f, 0.0f);
	void _apply_haze();
	void _restore_fog();
	// Far rain and snow shafts drawn over the scene (weather_shafts.cpp): a screen quad marching the sky's shaft
	// functions up to the depth buffer, so a shaft stands in front of a far ridge as well as against the sky.
	bool distant_shafts = true;
	bool cloud_cover_map = true;
	bool cover_map_applied = false; // the sky reads the baked pair (_apply_cover_map)
	class MeshInstance3D *shafts_mesh = nullptr;
	Ref<ShaderMaterial> shafts_material;
	LocalVector<StringName> shafts_params; // the sky's parameters it copies (_sky_param_names())
	void _update_shafts();
	void _free_shafts();
	// The material of a table drawn on the GPU for the sky. Its shader compiles in the background, and until that is done
	// the material has none and this returns false: a table drawn before that would hold the frame for the compile, and
	// the sky draws without the table meanwhile.
	static bool _table_material_ready(Ref<ShaderMaterial> &r_material, Ref<ShaderReplacement> &r_compile, std::initializer_list<const char *> p_code);
	// The sky-view table (Hillaire 2020): the far air and ground, baked once a frame for the sky's air pass.
	bool sky_view_table = true;
	class SubViewport *sky_view_viewport = nullptr;
	Ref<ShaderMaterial> sky_view_material;
	Ref<ShaderReplacement> sky_view_compile;
	LocalVector<StringName> sky_view_params;
	void _update_sky_view_table();
	void _free_sky_view_table();
	void _update_sky_reprojection_layer();
	// The cells' reach (weather_cloud_cell_mask.cpp): which neighbouring cumulus cells can reach each texel of the
	// cell lattice round the camera, 8 texels a cell.
	static constexpr int kCellMaskResolution = 512;
	bool cloud_cell_mask = true;
	class SubViewport *cell_mask_viewport = nullptr;
	Ref<ShaderMaterial> cell_mask_material;
	Ref<ShaderReplacement> cell_mask_compile;
	float cell_mask_evolve = 0.0f;
	void _update_cloud_cell_mask();
	void _free_cloud_cell_mask();
	// The cell table (weather_cloud_cell_mask.cpp): each cell's draw in the mask's window, 7 texels a cell.
	bool cloud_cell_table = true;
	class SubViewport *cell_table_viewport = nullptr;
	Ref<ShaderMaterial> cell_table_material;
	Ref<ShaderReplacement> cell_table_compile;
	LocalVector<StringName> cell_table_params;
	// The parameters of p_material's shader that it shares with the sky, all but those starting with one of p_own. Read
	// once when the material is made: asking for a shader's list waits for a render thread of its own.
	static void _sky_param_names(const Ref<ShaderMaterial> &p_material, std::initializer_list<const char *> p_own, LocalVector<StringName> &r_names);
	static void _copy_sky_params(RID p_sky, RID p_to, const LocalVector<StringName> &p_names);
	void _update_cloud_cell_table(const Vector2 &p_corner, int p_cells);
	void _free_cloud_cell_table();
	// The clouds' sky visibility (weather_cloud_sky_vis.cpp): the sky light probes' optical depths baked round the camera.
	static constexpr int kSkyVisResolution = 192; // texels across
	static constexpr int kSkyVisLevels = 32; // texels up
	static constexpr float kSkyVisTexel = 64.0f; // m
	bool cloud_sky_vis = true;
	class SubViewport *sky_vis_viewports[2] = {};
	Ref<ShaderMaterial> sky_vis_materials[2]; // one shader
	Ref<ShaderReplacement> sky_vis_compile;
	LocalVector<StringName> sky_vis_params; // the same for both
	Vector4 sky_vis_box[2];
	Vector4 sky_vis_y[2];
	int sky_vis_baking = -1;
	int sky_vis_ready = -1;
	uint64_t sky_vis_frame = 0;
	double sky_vis_timer = 0.0;
	void _update_cloud_sky_vis();
	void _free_cloud_sky_vis();
	float _haze_weight(const HazeSource &p_source, const Vector3 &p_position) const;
	float _haze_base(const HazeSource &p_source) const;

	void _allocate();
	void _build_gusts(bool p_keep_phases);
	void _advance(double p_weather_dt, double p_real_dt);
	void _ease_base(double p_dt);
	void _follow(Vector3 p_center);
	void _shift(Vector2i p_new_origin);
	void _update_cells(double p_weather_dt);
	void _update_row(uint32_t p_row, CellPass *p_pass);
	void _gather_water_sources();
	void _set_base_to_settings();
	float _target_temperature() const;
	float _target_high_cloud_cover() const;
	float _target_mid_cloud_cover() const;
	float _net_radiation(const CellPass &p_pass, Vector3 p_position, float p_cover, float p_albedo = 0.1f) const;
	void _update_air();
	void _snap();
	void _editor_preview_changed();
	void _fill_gust_image();
	void _upload();
	HashSet<StringName> published_rects; // its rect globals, zeroed when it leaves the tree
	void _publish_globals();
	void _set_global(const StringName &p_name, const Variant &p_value, int p_type);
	Vector3 _follow_position() const;
	// The follow position as the main thread last found it: a contract read from a worker thread (snow, vegetation,
	// rocks laying out cells) must not touch the scene tree, so it takes this.
	mutable SpinLock follow_lock;
	mutable bool follow_non_finite_reported = false;
	mutable Vector3 follow_cache;
	mutable Vector3 self_cache;
	mutable ObjectID sky_clock_id;
	Vector3 _self_position() const;
	const Node *_sky_clock_node() const;
	Vector3 _contact_center() const; // the contact square's centre: the active camera, else the follow position

	float _cell_size() const { return extent / resolution; }
	float _sample(const Vector<float> &p_field, Vector2 p_xz, int p_stride = 1, int p_offset = 0) const;
	// The arithmetic behind _sample() and get_sun_visibility_at(), shared with Snapshot so both answer alike.
	static float _sample_grid(const Vector<float> &p_field, int p_n, float p_cell_size, Vector2i p_origin_cell, bool p_origin_valid, Vector2 p_xz, int p_stride, int p_offset);
	static float _sample_shadow(const Vector<float> &p_values, int p_res, float p_size, Vector3 p_axis_u, Vector3 p_axis_v, Vector2 p_corner, Vector3 p_position);
	Vector2 _shadow_corner_now() const;
	float _cloud_noise(Vector2 p_xz) const;
	float _cloud_stretch() const; // WeatherClouds::State::stretch
	Vector2 _cloud_stretched(Vector2 p_xz) const; // p_xz in the low cloud's stretched frame
	float _cloud_evolve() const;
	float _storm_weight(const Storm &p_storm) const;
	void _update_fire_clouds(double p_weather_dt);
	WeatherClouds::State _cloud_state() const;
	void _cloud_state_cover_map(WeatherClouds::State &r_st) const;
	void _start_shadow_bake();
	void _finish_shadow_bake(bool p_wait);
	void _apply_shadow();
	void _release_shadow_light();
	void _push_sky();
	Vector3 _gust_at(Vector3 p_position, Vector2 p_mean) const;
	float _patch_at(Vector2 p_xz, float p_height) const;
	Vector3 _eddy_at(const Vector3 &p_position, float p_height, float p_sigma) const;
	void _bake_shelter();
	bool _shelter_ready() const;
	void _check_shelter_movers();
	LocalVector<Pair<ObjectID, AABB>> shelter_movers; // obstacles of a few boxes, and their bounds at the last bake
	float shelter_mover_timer = 0.0f;
	int shelter_box_count = 0;
	void _update_terrain_wind();
	void _update_mountain_waves(float p_dt);
	void _update_lake_effect(float p_dt);
	void _apply_lake_field();
	void _apply_wave_field();
	float _wave_buoyancy() const;
	void _find_terrain_source();
	float _terrain_height(Vector2 p_xz) const;
	// Height above the ground: p_height when >= 0, else from the terrain under the point (or ground_height).
	float _height_above_ground(Vector3 p_position, float p_height, const float p_terrain[4]) const;

	WeatherSeason::Climate _season_climate() const;

	// Rain (weather_rain.cpp, docs/ideas/rain.md): the precipitation's phase with height, and the water the
	// canopy holds (Rutter et al. 1971, 1975), with its own map for rain readers.
	bool canopy_water_enabled = true;
	float canopy_storage = 1.0f; // mm, S: what a full canopy holds before it drips freely
	float canopy_free_throughfall = 0.25f; // p: the share of rain passing through the gaps
	Vector<float> cell_canopy; // mm, C
	Vector<float> cell_drip; // mm/h, the canopy's drainage D
	// Fog drip (docs/ideas/world-links.md, "Fog drip"): cloud water on the ground's level, as the sky's clouds hold it
	// where the terrain rises into them, combed out by the canopy (Lovett 1984: deposition = LWC x u x efficiency).
	bool fog_drip = true;
	// Orographic precipitation and the snow line by height (docs/ideas/world-links.md, "Snow line and upslope rain"):
	// each cell's rain scaled by the terrain climate's precipitation factor (WorldContracts' climate slot:
	// TerrainDataMap3D's Smith and Barstad 2004 field), and its phase by the air at the cell's own terrain height.
	bool orographic_rain = true;
	Vector<float> cell_oro; // the climate's precipitation factor per cell
	Vector<float> cell_height; // m, the terrain under each cell (NaN: not known)
	Vector2i oro_origin = Vector2i(INT32_MAX, INT32_MAX);
	double oro_age = 1e9;
	void _update_orography(double p_weather_dt);
	// Run-time ground edits (WorldGround.ground_edited; docs/ideas/landscape-runtime-edits.md, "Snow and water over
	// edits"): the terrain wind's heights and the cells' terrain heights under the edit are read again.
	void _on_ground_edited(const Rect2 &p_area);
	uint64_t ground_edit_reads = 0;
	// Cold air pools in hollows on clear calm nights (cold_pools).
	static constexpr float COLD_POOL_RADIUS = 600.0f; // m, the topographic position index's box
	bool cold_pools = true;
	float cold_pool_strength = 8.0f; // C below the free air at a deep basin's floor
	Vector<float> cell_pool; // C, deficit per cell
	// Night drainage (katabatic) winds: per cell the slope flow's jet (x, z m/s at its peak) and the jet's height (m).
	bool drainage_winds = true;
	float drain_level = 0.0f; // 0..1, the night's forcing relaxed over half an hour
	bool upslope_winds = true;
	float upslope_level = 0.0f; // 0..1, the day's forcing relaxed over an hour
	Vector<float> cell_ridge; // m, the cell's height over the mean within COLD_POOL_RADIUS (a ridge's prominence)
	void _update_ridge_clouds(double p_dt);
	// Late frost on new leaves (late_frost): per cell the worst recent spring frost, x its severity 0..1, y the
	// season's forcing (K days) at the cell's height that night, z the weather day it struck.
	bool late_frost = true;
	// Foehn in the lee of ranges (foehn_winds): per cell x the lee's warming (K), y its dew point change (K), z the
	// cloud gap (0..1), relaxed over an hour.
	bool foehn_winds = true;
	// Along-valley winds (valley_winds): per cell the up-valley direction (x, z) and the valley's depth (m); the
	// day's up-valley (+) or night's down-valley (-) forcing relaxed over two hours.
	bool valley_winds = true;
	float valley_level = 0.0f;
	Vector<float> cell_valley;
	void _update_valley_winds(float p_dt_h);
	Vector2 _valley_wind_at(const Vector2 &p_xz) const;
	Vector<float> cell_foehn;
	LocalVector<float> foehn_crest; // per cell the upwind crest, its distance and the windward foot (terrain and wind direction only)
	Vector<float> foehn_crest_heights; // the terrain and the march the crests were found for
	Vector3 foehn_crest_march; // up.x, up.y, steps
	float foehn_crest_cell = 0.0f;
	LocalVector<float> foehn_reach; // per cell, with the crests: the descent's smoothstep and the distance fade (exp)
	void _update_foehn(float p_dt_h);
	Vector3 _foehn_at(const Vector2 &p_xz) const;
	Vector<float> cell_leaf_frost;
	void _update_leaf_frost();
	Vector<float> cell_drain;
	// _update_drainage()'s slope per cell (down x, down z, sin of the slope angle, its smoothstep), kept while the
	// cells' heights and size are those it was taken from.
	LocalVector<float> drain_geom;
	LocalVector<float> drain_geom_height;
	float drain_geom_cs = 0.0f;
	void _update_drainage(float p_dt_h);
	Vector3 _drainage_wind_at(const Vector3 &p_position, float p_height) const;
	Vector<float> cell_pool_depth; // m, the cell below the mean height round it
	void _update_pool_depths();
	void _update_cold_pools(double p_weather_dt);
	// Valley fog (radiation fog filling the cold pools to where their air is saturated): its depth per cell, drawn
	// as one FogVolume over the map whose fog shader reads the tops from a texture.
	bool valley_fog = true;
	float valley_fog_density = 0.02f; // 1/m: about 200 m visibility inside (Koschmieder 3.9 / V)
	float valley_fog_multiple_scatter = 1.0f; // scale of the multiple-scattering light added inside
	// The higher octaves' share of the scattered light: Wrenninge et al. 2013 scale the scattering by a per octave
	// (a <= b keeps energy; 0.5 their example), summed from the second octave on: a / (1 - a) = 1.
	static constexpr float VALLEY_FOG_MS_OCTAVES = 1.0f;
	Vector<float> cell_valley_fog; // m of fog over the cell's ground
	float valley_fog_max = 0.0f; // m, the deepest this update (0: none)
	Vector2 valley_fog_span; // the fog's lowest ground and highest top, m
	Ref<Image> valley_fog_image;
	Vector<uint8_t> valley_fog_bytes; // what the texture holds: an update that makes the same bytes uploads nothing
	Ref<ImageTexture> valley_fog_texture;
	FogVolume *valley_fog_volume = nullptr;
	Ref<ShaderMaterial> valley_fog_material;
	// Falling rain and snow's haze in curtains near the camera (weather_haze.cpp).
	bool rain_curtains = true;
	FogVolume *curtain_volume = nullptr;
	Ref<ShaderMaterial> curtain_material;
	Vector3 curtain_drift;
	void _apply_curtains(float p_sigma, float p_albedo, float p_fall, float p_rain_ref, const Vector3 &p_at, float p_reach, float p_dt);
	void _update_valley_fog(float p_dt_h);
	void _apply_valley_fog(bool p_active);
	// Ground mist (docs/ideas/ground-mist.md): shallow radiation fog over open ground round the camera, drawn in banks
	// and wisps that drift with the air near the ground, past the froxels as height fog.
	bool ground_mist = true;
	float ground_mist_density = 0.03f; // 1/m inside a bank: thin ground fog (Kunkel 1984)
	float ground_mist_depth = 2.0f; // m, the layer's mean top over flat ground (shallow fog)
	float ground_mist_pixel_distance = 3000.0f; // m, drawn per pixel this close (FogVolume.pixel_distance)
	float ground_mist_override = -1.0f; // the amount forced, 0..1; < 0 follows the weather
	float ground_mist_amount = 0.0f; // 0..1, the mist formed so far
	uint64_t ground_mist_snap_serial = 0; // the snap_serial the mist last jumped with
	static constexpr int GROUND_MIST_N = 512; // over the froxels' reach (1.5 km: 5.9 m texels, fine enough for hollows)
	LocalVector<float> ground_mist_ground; // per texel: ground height (m), the depth's factor (hollow, slope)
	Vector2 ground_mist_origin;
	float ground_mist_step = 0.0f;
	float ground_mist_lo = 0.0f;
	float ground_mist_hi = 0.0f;
	Ref<ImageTexture> ground_mist_texture;
	FogVolume *ground_mist_volume = nullptr;
	Ref<ShaderMaterial> ground_mist_material;
	Vector2 ground_mist_drift;
	Vector2 ground_mist_meander;
	float ground_mist_time = 0.0f;
	Vector4 ground_mist_near; // a near-field mist's centre and radius (VegetationMist3D's fluid); w 0: none
	float _ground_mist_target() const;
	void _update_ground_mist(float p_dt_h);
	static constexpr int GROUND_MIST_WATER_N = 64; // the coarse grid the lakes are found on (23 m cells)
	struct GroundMistBake {
		bool active = false;
		Vector2 origin;
		float step = 0.0f;
		float at_y = 0.0f;
		int row = 0; // < 0: coarse water rows
		bool water = false; // lakes read (not on the first, immediate bake)
		float lo = 0.0f;
		float hi = 0.0f;
		LocalVector<float> g;
		LocalVector<uint8_t> lake;
	} ground_mist_bake;
	bool ground_mist_watered = false; // the grid in use read the lakes
	void _bake_ground_mist(const Vector3 &p_at, float p_radius); // starts a bake
	bool _step_ground_mist_bake(uint64_t p_budget_usec); // true when it finished
	Vector2 _ground_mist_ground_at(const Vector3 &p_position) const; // ground height, the depth's factor (hollow, slope)
	float _ground_mist_effective_amount() const;
	void _apply_ground_mist(bool p_active, const Vector3 &p_at, float p_reach, float p_dt);
	float _cold_pool_at(const Vector3 &p_position) const;
	void _air_at(const Vector3 &p_position, float p_dew_point, float &r_temperature, float &r_humidity) const;
	Vector<float> cell_fog; // g/m3 of cloud water at the canopy
	Vector<float> cell_fog_drip; // mm/h, the fog's share of the drainage
	// The height each cell's canopy is read at for the fog (ground + 0.7 of the canopy, at least 1 m) and that lift:
	// both come from the terrain wind's ground and the shelter's canopy, so they are kept until either is baked
	// again or the map moves (_rain_update read them 16k times every cell update).
	LocalVector<float> fog_site_y;
	LocalVector<float> fog_site_above;
	struct FogSiteKey {
		uint64_t terrain_serial = 0;
		uint64_t shelter_serial = 0;
		Vector2i origin;
		int n = 0;
		float cell_size = 0.0f;
		float ground_height = 0.0f;
		bool terrain_valid = false;
		bool shelter_valid = false;
		bool origin_valid = false;
		bool operator==(const FogSiteKey &p_o) const {
			return terrain_serial == p_o.terrain_serial && shelter_serial == p_o.shelter_serial && origin == p_o.origin && n == p_o.n && cell_size == p_o.cell_size && ground_height == p_o.ground_height && terrain_valid == p_o.terrain_valid && shelter_valid == p_o.shelter_valid && origin_valid == p_o.origin_valid;
		}
	};
	FogSiteKey fog_site_key;
	bool fog_site_built = false;
	// Freezing rain (weather_rain.cpp, docs/ideas/trees.md 5be): a warm layer aloft (its peak, C above freezing) melts the
	// snow falling through it; under sub-zero air at the ground the drops arrive supercooled and freeze where they land,
	// glaze. 0: no warm layer, the phase is rain_fraction()'s.
	float warm_nose_temperature = 0.0f;
	// The warm layer's base, m above the map's ground: the cold layer under it refreezes the drops to ice pellets
	// when it is deep and cold enough (Bourgouin 2000). Ground at or above it is in the warm air: plain rain.
	float warm_nose_base = 1000.0f;
	float ice_storm_glaze = 0.0f; // mm, test knob: every cell holds at least this glaze
	void _glaze_update(float p_dt_h);
	Vector<float> cell_glaze; // mm of radial clear ice on an exposed twig (Jones 1998)
	// Rime on an exposed twig (Makkonen 2000), mm times the unit vector into the wind it grew from (x, z).
	Vector<float> cell_rime_x;
	Vector<float> cell_rime_z;
	bool rime = true;
	// Sea spray (weather_spray.cpp, docs/ideas/world-links.md "Sea spray"): drops torn from breaking waves
	// (WorldWater.breaking_at) carried downwind over a fine square round the follow point, settling on the shore:
	// coarse drops within tens of metres (they wet), fine salt aerosol over hundreds. Salt stays on surfaces until
	// rain washes it off.
	bool sea_spray = true;
	float sea_spray_extent = 512.0f; // m, the square's side
	int sea_spray_resolution = 128;
	struct Spray {
		int n = 0;
		float cell = 4.0f;
		Vector2i origin; // world cell index of cell (0, 0)
		bool valid = false;
		bool sources_valid = false;
		bool any_breaking = false;
		int source_row = 0;
		// The ground read everywhere again in the first sweep after GROUND_REREAD_S of weather time: NWS "heavy snow"
		// is 10 cm in 12 h, its fiercest bursts 5 to 8 cm/h (weather.gov snowfall rate threat), so 10 min moves the
		// ground about a centimetre at worst, far below a breaker's lift (the transport's rise test). Ruts likewise.
		static constexpr float GROUND_REREAD_S = 600.0f;
		float ground_age = 0.0f; // weather s since the last full read began
		bool ground_rereading = false; // this sweep reads the ground everywhere
		// The sources are swept once per SOURCE_SWEEP_S of weather time (a band of rows each step, owed rows carried in
		// sweep_rows), not a fixed band per physics tick: what they read (tide, sea state, a river's level) moves with
		// weather time, and nothing moves while it stands still. The transport's steady state only holds over the air's
		// transit time across the square (512 m at 4 m/s is about 2 min), far longer than a sweep.
		static constexpr float SOURCE_SWEEP_S = 4.0f;
		float sweep_rows = 0.0f;
		// The steady transport is solved again only when what it reads changes (Nystrom, Game Programming Patterns,
		// "Dirty Flag"): a finished sweep that changed a source or the ground, cells newly read as the square moves,
		// the wind past SOLVE_WIND_SPEED (relative) or SOLVE_WIND_TURN (rad) since the last solve.
		static constexpr float SOLVE_WIND_SPEED = 0.01f;
		static constexpr float SOLVE_WIND_TURN = 0.01f;
		bool sources_changed = false; // since the last solve
		bool solve_now = true; // set by a finished sweep or fresh cells
		bool solved = false;
		float solved_u10 = 0.0f;
		Vector2 solved_dir;
		bool fresh_pending = false; // the square moved: the cells new to it are read in the next step, all at once
		bool cell_spray_dirty = true; // the map cells' mean wants taking again (a solve, a move of the map)
		Vector2i cell_spray_origin;
		float cell_spray_cs = 0.0f;
		Vector<float> breaking; // m, WorldWater.breaking_at over water; -1 on land
		Vector<float> ground; // m; NaN where not read yet
		Vector<uint8_t> ground_retry; // 1 where the ground had no answer yet (ground holds a stand-in): read again next sweep
		Vector<float> rate; // mm/h of spray settling
		Vector<float> salt_rate; // g/m2/h
		Vector<float> film; // mm of spray water on surfaces
		Vector<float> salt; // g/m2 on surfaces
		Ref<Image> image;
		Ref<ImageTexture> texture;
		bool global_added = false;
	} spray;
	Vector<float> cell_spray; // mm/h of sea spray settling, the spray square averaged onto the map's cells
	void _spray_step(double p_weather_dt);
	void _spray_follow(Vector3 p_center);
	void _spray_sources(int p_rows);
	void _spray_read_cells(const LocalVector<int> &p_cells, bool p_reread_ground);
	void _spray_solve();
	void _spray_upload();
	float _spray_sample(const Vector<float> &p_field, Vector3 p_position) const;
	static void _bind_spray_methods();
	Ref<Image> rain_image;
	bool wet_lies = true; // What the uploaded maps hold anywhere (EmptyEffectMaps).
	bool frost_lies = true;
	bool rain_lies = true;
	Vector<uint8_t> rain_bytes; // what the rain texture holds: the same bytes upload nothing
	Ref<ImageTexture> rain_texture;
	bool rain_global_added = false;
	void _rain_allocate();
	void _rain_shift(Vector2i p_delta);
	void _rain_update(double p_weather_dt);
	void _rain_upload();
	float _runoff_wetness(int p_cell) const;
	// The upload's half-float packing, by rows on the worker pool (the main thread waits; same values as packing in turn).
	struct UploadPass {
		uint16_t *wind = nullptr;
		uint16_t *state = nullptr;
		uint16_t *frost = nullptr;
		float storage = 1.0f;
		std::atomic<bool> wet{ false }; // Some texel is wet, and some frosted or rimed.
		std::atomic<bool> frosted{ false };
	};
	void _upload_row(uint32_t p_row, UploadPass *p_pass);
	void _forget_lies(bool p_published);
	static void _bind_rain_methods();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The map other nodes read: the last one that entered the tree.
	static WeatherMap3D *get_active() { return active; }

	void set_extent(float p_extent);
	float get_extent() const { return extent; }
	void set_resolution(int p_resolution);
	int get_resolution() const { return resolution; }
	void set_follow_target(const NodePath &p_path);
	NodePath get_follow_target() const { return follow_target; }
	void set_update_rate(float p_rate);
	float get_update_rate() const { return update_rate; }
	void set_time_scale(float p_scale);
	float get_time_scale() const { return time_scale; }
	void set_transition_time(float p_time);
	float get_transition_time() const { return transition_time; }
	void set_ground_height(float p_height);
	float get_ground_height() const { return ground_height; }

	void set_wind_speed(float p_speed);
	float get_wind_speed() const { return wind_speed; }
	float get_wind_speed_bound() const;
	void set_wind_direction(Vector2 p_direction);
	Vector2 get_wind_direction() const { return wind_direction; }
	void set_roughness_length(float p_z0);
	float get_roughness_length() const { return roughness_length; }
	float get_roughness_now() const { return cur_roughness; }
	void set_snow_roughness_enabled(bool p_enabled) { snow_roughness_enabled = p_enabled; }
	bool is_snow_roughness_enabled() const { return snow_roughness_enabled; }
	static float snow_roughness(float p_ground_z0, float p_snow_depth);
	void set_gust_intensity(float p_scale);
	float get_gust_intensity() const { return gust_intensity; }
	void set_cloud_cover(float p_cover);
	float get_cloud_cover() const { return cloud_cover; }
	void set_cloud_type(float p_type);
	float get_cloud_type() const { return cloud_type; }
	void set_cloud_variation(float p_variation);
	float get_cloud_variation() const { return cloud_variation; }
	void set_cloud_scale(float p_scale);
	float get_cloud_scale() const { return cloud_scale; }
	void set_rain_rate(float p_rate);
	float get_rain_rate() const { return rain_rate; }
	void set_temperature(float p_celsius);
	float get_temperature() const { return temperature; }
	// The air now, as everything that melts, freezes, dries, burns or fogs reads it: the eased state (the
	// settings, or the climate's day, are its targets) through the day's cycle.
	float get_air_temperature() const { return cur_air_temperature; }
	float get_air_humidity() const { return cur_air_humidity; }
	float get_air_mean_temperature() const { return cur_temperature; } // the day's mean, without the cycle
	// Open water's surface temperature (C): lakes and the sea follow the air's seasonal mean about a month
	// late (Livingstone and Lotter 1998), never below freezing; without a climate, the day's mean air.
	float get_water_temperature() const;
	// Set it (C) to override that; below -99 follows the climate again.
	void set_water_temperature(float p_celsius) { water_temperature_set = p_celsius; }
	float get_water_temperature_setting() const { return water_temperature_set; }
	float get_air_dew_point() const;
	// The live air at a point: the air above (or below) the map's ground height by the standard lapse rate,
	// 6.5 K/km (ICAO), with the dew point falling 1.8 K/km (the vapour mixing up unchanged).
	float get_air_temperature_at(Vector3 p_position) const;
	float get_air_humidity_at(Vector3 p_position) const;
	float get_sun_sine() const { return cur_sun_sine; }
	void set_air_follows_climate(bool p_enabled);
	bool get_air_follows_climate() const { return air_follows_climate; }
	void set_air_daily_cycle(bool p_enabled);
	bool get_air_daily_cycle() const { return air_daily_cycle; }
	void set_daily_temperature_range(float p_kelvin);
	float get_daily_temperature_range() const { return daily_temperature_range; }
	void set_sun_drying(bool p_enabled);
	bool get_sun_drying() const { return sun_drying; }
	void set_dew_and_frost(bool p_enabled);
	bool get_dew_and_frost() const { return dew_and_frost; }
	// Hoarfrost on exposed surfaces (mm of water) and their temperature (C): the air's plus the radiative
	// cooling of a clear night or the sun's warming (from the cells' net radiation).
	float get_frost_at(Vector3 p_position) const;
	float get_surface_temperature_at(Vector3 p_position) const;
	// Parton and Logan's (1981) day: 0 at the minimum just after sunrise, 1 at the afternoon peak.
	static float diurnal_shape(float p_solar_hour, float p_day_length);
	// Evaporation from a wet surface (mm/h), Penman-Monteith (FAO-56 eq. 3) with no surface resistance, the
	// ground heat FAO-56's hourly share of the net radiation (W/m2); signed (< 0: dew).
	// Net radiation (W/m2) on open ground of an albedo at a point, for the WorldWeather contract.
	static float penman_evaporation(float p_net_radiation, float p_wind_2m, float p_celsius, float p_humidity, float p_roughness = 0.03f);
	float get_net_radiation_at(Vector3 p_position, float p_albedo = 0.23f) const;
	// Share of precipitation that falls as rain at an air temperature and relative humidity (0..1), the
	// complement of the snowfall fraction of Jennings et al. (2018).
	static float rain_fraction(float p_celsius, float p_humidity);
	static float depression_storage(float p_slope);
	void set_humidity(float p_humidity);
	float get_humidity() const { return humidity; }
	// Background aerosol haze (docs/ideas/weather.md, "Godrays"): what lets the sun's shafts show.
	void set_aerosol_haze(bool p_enabled);
	void set_traced_haze(bool p_enabled);
	bool get_traced_haze() const { return traced_haze; }
	void set_far_layers(bool p_enabled) { far_layers = p_enabled; }
	bool get_far_layers() const { return far_layers; }
	bool get_aerosol_haze() const { return aerosol_haze; }
	void set_haze_visibility(float p_km);
	float get_haze_visibility() const { return haze_visibility; }
	void set_haze_height(float p_m);
	float get_haze_height() const { return haze_height; }
	// Extinction (1/m) at the ground of the aerosol haze for a dry visibility (km) and relative humidity.
	static float aerosol_extinction(float p_dry_visibility_km, float p_humidity);
	void set_surface_storage(float p_mm);
	float get_surface_storage() const { return surface_storage; }
	void set_puddle_max_depth(float p_mm);
	float get_puddle_max_depth() const { return puddle_max_depth; }
	void set_puddle_drain_rate(float p_mm_per_hour);
	float get_puddle_drain_rate() const { return puddle_drain_rate; }
	void set_painted_map(const Ref<Texture2D> &p_map);
	Ref<Texture2D> get_painted_map() const { return painted_map; }
	void set_painted_map_rect(Rect2 p_rect);
	Rect2 get_painted_map_rect() const { return painted_map_rect; }
	void set_publish_shader_globals(bool p_enabled);
	bool get_publish_shader_globals() const { return publish_shader_globals; }

	void set_contact_wetness_enabled(bool p_enabled);
	bool is_contact_wetness_enabled() const { return contact_wetness_enabled; }
	void set_contact_wetness_resolution(int p_resolution);
	int get_contact_wetness_resolution() const { return contact_wetness_resolution; }
	void set_contact_wetness_size(float p_size);
	float get_contact_wetness_size() const { return contact_wetness_size; }
	void set_contact_wetness_dry_time(float p_seconds);
	float get_contact_wetness_dry_time() const { return contact_wetness_dry_time; }
	// Wets a disc where water touched (a splash, a wading leg, a dripping body), 0..1.
	void add_contact_wetness(Vector3 p_position, float p_radius, float p_amount = 1.0f);
	// Wets from a grid of 0..1 values over p_rect (world XZ), e.g. a live water area's wet cells.
	void add_contact_wetness_grid(const PackedFloat32Array &p_values, int p_width, int p_height, Rect2 p_rect);
	void add_contact_wetness_cells(const float *p_values, int p_width, int p_height, Rect2 p_rect);
	float get_contact_wetness_at(Vector3 p_position) const;
	// How long contact wetness takes to fall to 1/e now (s, weather time); 0 = it is not drying (rain).
	float get_contact_drying_time() const;
	Rect2 get_contact_wetness_rect() const { return contact.rect(); }

	void set_cloud_base_height(float p_height);
	float get_cloud_base_height() const { return cloud_base_height; }
	void set_cloud_regime_from_weather(bool p_enabled);
	bool is_cloud_regime_from_weather() const { return cloud_regime_from_weather; }
	float get_cloud_base_now() const;
	float get_convective_heating() const { return cur_heating; }
	float get_cirrocumulus_share() const;
	float get_cloud_base_at(Vector3 p_position) const;
	float _target_cloud_type() const;
	void set_cloud_thickness(float p_thickness);
	float get_cloud_thickness() const { return cloud_thickness; }
	void set_cloud_density(float p_density);
	float get_cloud_density() const { return cloud_density; }
	void set_cloud_shape_scale(float p_scale);
	float get_cloud_shape_scale() const { return cloud_shape_scale; }
	void set_cloud_evolution(bool p_enabled);
	bool get_cloud_evolution() const { return cloud_evolution; }
	void set_cloud_lifetime(float p_seconds);
	float get_cloud_lifetime() const { return cloud_lifetime; }
	void set_cloud_churn(float p_speed);
	float get_cloud_churn() const { return cloud_churn; }
	void set_cloud_shear(float p_scale);
	float get_cloud_shear() const { return cloud_shear; }
	void set_cloud_size_mix(float p_mix);
	float get_cloud_size_mix() const { return cloud_size_mix; }
	void set_cloud_wind_stretch(float p_scale);
	float get_cloud_wind_stretch() const { return cloud_wind_stretch; }
	void set_high_cloud_cover(float p_cover);
	float get_high_cloud_cover() const { return high_cloud_cover; }
	void set_high_cloud_height(float p_height);
	float get_high_cloud_height() const { return high_cloud_height; }
	void set_high_cloud_optical_depth(float p_tau);
	float get_high_cloud_optical_depth() const { return high_cloud_optical_depth; }
	void set_mid_cloud_cover(float p_cover);
	float get_mid_cloud_cover() const { return mid_cloud_cover; }
	void set_mid_cloud_height(float p_height);
	float get_mid_cloud_height() const { return mid_cloud_height; }
	void set_mid_cloud_thickness(float p_thickness);
	float get_mid_cloud_thickness() const { return mid_cloud_thickness; }
	void set_mid_cloud_optical_depth(float p_tau);
	float get_mid_cloud_optical_depth() const { return mid_cloud_optical_depth; }
	void set_cloud_time(double p_seconds);
	double get_cloud_time() const { return cloud_time; }
	void set_sun_light(const NodePath &p_path);
	NodePath get_sun_light() const { return sun_light; }
	void set_cloud_shadow_extent(float p_extent);
	float get_cloud_shadow_extent() const { return cloud_shadow_extent; }
	void set_cloud_shadow_resolution(int p_resolution);
	int get_cloud_shadow_resolution() const { return cloud_shadow_resolution; }
	void set_cloud_shadow_interval(float p_seconds);
	float get_cloud_shadow_interval() const { return cloud_shadow_interval; }
	void set_cloud_sky_occlusion(bool p_enabled);
	bool get_cloud_sky_occlusion() const { return cloud_sky_occlusion; }

	void set_terrain_wind_enabled(bool p_enabled);
	bool is_terrain_wind_enabled() const { return terrain_wind_enabled; }
	void set_terrain_source(const NodePath &p_path);
	NodePath get_terrain_source() const { return terrain_source; }
	void set_terrain_collision_mask(uint32_t p_mask);
	uint32_t get_terrain_collision_mask() const { return terrain_collision_mask; }
	void set_terrain_wind_extent(float p_extent);
	float get_terrain_wind_extent() const { return terrain_wind.extent; }
	void set_terrain_wind_resolution(int p_resolution);
	int get_terrain_wind_resolution() const { return terrain_wind.resolution; }
	void set_terrain_curvature_length(float p_length);
	float get_terrain_curvature_length() const { return terrain_wind.curvature_length; }
	void set_terrain_slope_weight(float p_weight);
	float get_terrain_slope_weight() const { return terrain_wind.slope_weight; }
	void set_terrain_curvature_weight(float p_weight);
	float get_terrain_curvature_weight() const { return terrain_wind.curvature_weight; }
	void set_terrain_lee_reach(float p_reach);
	float get_terrain_lee_reach() const { return terrain_wind.lee_reach; }
	void set_terrain_lee_strength(float p_strength);
	float get_terrain_lee_strength() const { return terrain_wind.lee_strength; }
	void set_terrain_floor(float p_floor);
	float get_terrain_floor() const { return terrain_wind.floor; }
	// Rebuild the terrain wind now (after the terrain changed), sampling every height at once.
	void rebake_terrain_wind();
	int64_t get_ground_edit_reads() const { return int64_t(ground_edit_reads); }
	bool is_terrain_wind_ready() const { return terrain_wind.valid; }
	float get_terrain_wind_derive_time() const { return terrain_wind.derive_ms; }
	Rect2 get_terrain_wind_rect() const { return terrain_wind.valid ? terrain_wind.rect() : Rect2(); }
	// The terrain's MicroMet speed weighting at a point (1: flat), its diverting angle (rad), the ground
	// height it sampled (NaN outside the square) and Sx, the steepest rise upwind within lee_reach (rad;
	// positive in a ridge's lee, Winstral et al. 2002).
	float get_terrain_speed_factor_at(Vector3 p_position) const;
	float get_terrain_divert_at(Vector3 p_position) const;
	float get_terrain_ground_at(Vector3 p_position) const;
	float get_terrain_lee_at(Vector3 p_position) const;

	void set_shelter_enabled(bool p_enabled);
	bool get_shelter_enabled() const { return shelter_enabled; }
	void set_shelter_extent(float p_extent);
	float get_shelter_extent() const { return shelter.extent; }
	void set_shelter_resolution(int p_resolution);
	int get_shelter_resolution() const { return shelter.resolution; }
	void set_canopy_map(const Ref<Texture2D> &p_map);
	// The same with the texture's image at hand: reading it back from the GPU waits for every frame in flight.
	void set_canopy_map_image(const Ref<Texture2D> &p_map, const Ref<Image> &p_image);
	Ref<Texture2D> get_canopy_map() const { return canopy_map; }
	void set_canopy_map_rect(Rect2 p_rect);
	Rect2 get_canopy_map_rect() const { return shelter.canopy_rect; }
	void set_canopy_map_max_height(float p_height);
	float get_canopy_map_max_height() const { return shelter.canopy_max_height; }
	void set_gust_patch_size(float p_size);
	float get_gust_patch_size() const { return gust_patch_size; }
	void set_gust_patch_strength(float p_strength);
	float get_gust_patch_strength() const { return gust_patch_strength; }
	void set_eddy_size(float p_size);
	float get_eddy_size() const { return eddy_size; }
	void set_eddy_strength(float p_strength);
	float get_eddy_strength() const { return eddy_strength; }
	float get_eddy_share() const;
	// sigma_u for a 10 m wind over this map's roughness: 2.4 u* (Panofsky and Dutton 1984), the one every
	// precipitation and particle system scales its turbulence by.
	float get_sigma_u(float p_wind10) const;
	// Curl noise (Bridson et al. 2007): the divergence-free eddy velocity (m/s per unit spread) at a point in units of
	// eddy_size, with the ground ramp at p_height_over_size; the shaders' weather_eddy() is the same field.
	static Vector3 eddy_curl(const Vector3 &p_q, float p_height_over_size);
	static constexpr int EDDY_PERIOD = 256;
	int add_canopy(Vector2 p_center, float p_radius, float p_height, float p_density = 2.5f);
	void remove_canopy(int p_id);
	int add_shelter_box(const AABB &p_box);
	void remove_shelter_box(int p_id);
	void clear_shelter();
	void rebake_shelter();
	float get_shelter_bake_time() const { return shelter.bake_ms; }
	// Mean wind at a height over the open-ground wind there: canopy and lee, 0..1.
	float get_shelter_at(Vector3 p_position, float p_height_above_ground = -1.0f) const;
	// Wind-blocking obstacles (the weather_shelter group, add_shelter_box): their height over the ground at a
	// point, m, and the lee factor of those upwind near the ground (0.15 in a cavity, 1 in the open).
	float get_obstacle_height_at(Vector3 p_position) const;
	float get_obstacle_lee_at(Vector3 p_position) const;
	// The canopy over a point: its height (m) and the share of the sky it closes (0..1).
	float get_canopy_height_at(Vector3 p_position) const;
	float get_canopy_closure_at(Vector3 p_position) const;
	// Water a node delivers to the ground in place of the precipitation over its rect (a snowpack's melt
	// and the rain through it), mm/h on a p_resolution square. Copied; call again to update.
	void set_surface_water_source(Object *p_owner, const PackedFloat32Array &p_rates, int p_resolution, Rect2 p_rect);
	void set_surface_water_source_cells(ObjectID p_owner, const Vector<float> &p_rates, int p_resolution, Rect2 p_rect);
	void clear_surface_water_source(Object *p_owner);
	Ref<Texture2D> get_shelter_texture() const { return shelter.texture; }
	Rect2 get_shelter_rect() const { return shelter.rect(); }
	static String get_wind_shader_code();
	// The mineral dust's single-scattering albedo per scatter (rgb at 610, 550, 465 nm) and its asymmetry (w): the one
	// value the sky, haze and every dust volume use (the weather_dust_albedo global).
	static Vector4 get_dust_albedo();

	// Jump the eased state to the settings (no transition), e.g. when a scene loads.
	void snap_to_settings();
	// Run the weather forward by p_seconds of weather time at once (wetting, drying, storms).
	void advance(float p_seconds);

	// A passing shower (add_shower): one convective rain cell under a cumulus congestus, no anvil and no downburst.
	// Radar-tracked convective cells: rain above 1 mm/h over an effective radius of 2 to 4 km (Moseley et al. 2019's
	// tracks; the rain rate falling off from the core, von Hardenberg et al. 2003); a cell is counted from 40 dBZ,
	// about 12 mm/h by Z = 300 R^1.4 (Goudenhoofdt and Delobbe 2013), and a single cell lives 25 min on average
	// (their simple tracks). The Gaussian core's 1/e radius of 1300 m puts the 1 mm/h edge 2 km out.
	static constexpr float SHOWER_RADIUS = 1300.0f; // m
	static constexpr float SHOWER_RAIN = 12.0f; // mm/h, peak
	static constexpr float SHOWER_LIFETIME = 1500.0f; // s
	static constexpr float SHOWER_TYPE = 0.8f; // cumulus congestus: the tallest type short of a cumulonimbus
	int add_storm(Vector2 p_position, float p_radius, float p_rain_rate, float p_outflow, float p_lifetime, float p_age = 0.0f);
	void remove_storm(int p_id);
	void set_storm_age(int p_id, float p_seconds);
	int add_shower(Vector2 p_position, float p_radius = SHOWER_RADIUS, float p_rain_rate = SHOWER_RAIN, float p_lifetime = SHOWER_LIFETIME, float p_age = 0.0f);
	float get_storm_age(int p_id) const;
	void clear_storms();
	int get_storm_count() const { return storms.size(); }
	int add_vortex(const Vector3 &p_position, float p_radius, float p_swirl, float p_updraft, float p_spin = 1.0f);
	void set_vortex(int p_id, const Vector3 &p_position, float p_radius, float p_swirl, float p_updraft);
	void remove_vortex(int p_id);
	int get_vortex_count() const { return vortices.size(); }
	Vector3 get_vortex_wind_at(const Vector3 &p_position, float p_height_above_ground = 10.0f) const;
	// A travelling gust front (docs/ideas/gust-fronts.md): from p_origin along p_direction (x, z) at p_speed m/s, adding
	// p_peak m/s along it where it has reached, rising over p_rise s and dying away over p_decay s, fading across its path
	// (p_half_width m, a Gaussian), over the last 40% of p_reach m, and with height (Wood et al. 2001, p_depth m). Returns
	// its id; it ends by itself once spent. p_age starts it that many seconds along (as add_storm's age).
	int add_gust_front(const Vector3 &p_origin, const Vector2 &p_direction, float p_peak, float p_half_width = 2000.0f, float p_reach = 10000.0f, float p_speed = 15.0f, float p_rise = 60.0f, float p_decay = 130.0f, float p_depth = 400.0f, float p_age = 0.0f);
	void remove_gust_front(int p_id);
	void clear_gust_fronts();
	int get_gust_front_count() const { return gust_fronts.size(); }
	Vector3 get_gust_front_wind_at(const Vector3 &p_position, float p_height_above_ground = 10.0f) const;
	// The height profile of a front's wind (Wood, Kwok, Motteram and Fletcher 2001), 1 at the reference height.
	static float gust_front_profile(float p_height, float p_depth);
	// Smoke haze (docs/ideas/physx.md, "Smoke haze dims the sun").
	void set_smoke_haze(bool p_enabled);
	bool is_smoke_haze() const { return smoke_haze; }
	void set_smoke_lifetime(float p_seconds) { smoke_lifetime = MAX(p_seconds, 60.0f); }
	float get_smoke_lifetime() const { return smoke_lifetime; }
	void set_smoke_washout(bool p_v) { smoke_washout = p_v; }
	bool is_smoke_washout() const { return smoke_washout; }
	float get_smoke_at(Vector3 p_position) const; // g/m2 of particulate in the column
	void set_dust_storms(bool p_v);
	bool is_dust_storms() const { return dust_storms; }
	void set_dust_source_share(float p_v) { dust_source_share = CLAMP(p_v, 0.0f, 1.0f); }
	float get_dust_source_share() const { return dust_source_share; }
	void set_dust_clay(float p_v) { dust_clay = CLAMP(p_v, 0.0f, 40.0f); }
	float get_dust_clay() const { return dust_clay; }
	void set_dust_layer_depth(float p_v) { dust_layer_depth = CLAMP(p_v, 50.0f, 5000.0f); }
	float get_dust_layer_depth() const { return dust_layer_depth; }
	void set_dust_emission_scale(float p_v) { dust_emission_scale = MAX(p_v, 0.0f); }
	float get_dust_emission_scale() const { return dust_emission_scale; }
	float get_dust_at(Vector3 p_position) const; // g/m2 in the column
	float get_dust_top_at(Vector3 p_position) const; // m above the ground, the layer's top (the front's nose included)
	float get_dust_head_at(Vector3 p_position) const; // 0..1, the front's leading edge
	float get_dust_concentration_at(Vector3 p_position) const; // g/m3 at the point
	float get_dust_optical_depth_at(Vector3 p_position) const; // at 550 nm, the column
	float get_dust_flux_for(float p_wind10, float p_loose, float p_wetness) const; // g/m2/s raised (the source law)
	void add_dust(Vector3 p_position, float p_kg);
	void clear_dust();
	static float dust_flux(float p_ustar, float p_ustar_threshold, float p_clay_percent); // kg/m2/s
	float get_smoke_concentration_at(Vector3 p_position) const; // g/m3 at the point
	void set_smoke_in_pools(bool p_enabled);
	bool is_smoke_in_pools_enabled() const { return smoke_in_pools; }
	float get_smoke_optical_depth_at(Vector3 p_position) const; // at 550 nm
	// The direct sun's transmittance through the smoke layer (RGB) at a point, for a sun along p_to_sun.
	Vector3 get_smoke_transmittance(Vector3 p_position, Vector3 p_to_sun) const;
	// The direct sun's transmittance through the aerosol haze (aerosol_haze, grey) from a height (p_position.y) up
	// toward p_to_sun: the column above by the air mass of an exponential layer, as the sky's air takes it.
	float get_aerosol_transmittance(Vector3 p_position, Vector3 p_to_sun) const;
	void add_smoke(Vector3 p_position, float p_kg);
	void clear_smoke();
	void set_fire_clouds(bool p_enabled) { fire_clouds = p_enabled; }
	bool is_fire_clouds() const { return fire_clouds; }
	int get_fire_cloud_count() const;
	// The fire cloud a plume of p_heat watts of convective heat makes in this weather: x the plume's rise (m),
	// y the lifting condensation level (m above the ground), z the cloud's strength (0: none, 1: a full
	// cumulus over it; beyond 1, a pyrocumulonimbus).
	Vector3 get_fire_cloud_for(float p_heat) const;
	// The storm cells, and how far each has grown (0..1, its rise and decay over its lifetime).
	const Vector<Storm> &get_storms() const { return storms; }
	float get_storm_strength(const Storm &p_storm) const { return p_storm.ridge ? 0.0f : _storm_weight(p_storm); }
	// Haze from precipitation: each source (a SnowFall3D, rain) pushes its extinction (1/m), a height
	// scale for a layer near the ground (<= 0: uniform), its albedo, and optionally a centre and radius.
	// Sources add up. With drive_environment_fog, the uniform part goes into the environment's
	// exponential fog, lit by the sky (aerial perspective), and each layer into a lit FogVolume over
	// the ground; the path tracer reads both.
	void set_precipitation_extinction(Object *p_source, float p_sigma, float p_height_scale, float p_albedo = 0.95f, Vector3 p_centre = Vector3(), float p_radius = 0.0f, float p_fall_speed = 0.0f);
	void set_rain_curtains(bool p_enabled);
	bool is_rain_curtains() const { return rain_curtains; }
	void clear_precipitation_extinction(Object *p_source);
	float get_precipitation_extinction_at(Vector3 p_position) const;
	void set_drive_environment_fog(bool p_enabled);
	bool get_drive_environment_fog() const { return drive_environment_fog; }

	// The cloud layer as the sky draws it now.
	WeatherClouds::State get_cloud_state() const { return _cloud_state(); }
	// The top of the cloud the sky draws over a point (world y, m): the base plus the column's
	// height for its cloud type, up to three times cloud_thickness in a storm's core.
	float get_cloud_top_at(Vector3 p_position) const;

	// Air velocity at a world position (m/s), mean wind on the log law plus gusts.
	// p_height_above_ground < 0 takes it from ground_height.
	Vector3 get_wind_at(Vector3 p_position, float p_height_above_ground = -1.0f) const;
	// Mean wind at 10 m, no gusts (x, z).
	// The mean wind aloft (x, z), for clouds and anything above the surface layer: the log law up to the top
	// of the boundary layer (boundary_layer_height), veering with height through the Ekman spiral (to the right
	// in the northern hemisphere, by about 20 degrees over the sea and 30 over land, Holton 2004), then the
	// free-air wind growing by wind_shear_aloft per km (the thermal wind). p_altitude: m above the ground.
	Vector2 get_wind_aloft(Vector3 p_position, float p_altitude) const;
	Vector2 get_cloud_steering() const;
	void set_boundary_layer_height(float p_height) { boundary_layer_height = MAX(p_height, 50.0f); }
	float get_boundary_layer_height() const { return boundary_layer_height; }
	void set_boundary_layer_diurnal(bool p_enabled);
	bool is_boundary_layer_diurnal() const { return boundary_layer_diurnal; }
	// The mixed layer's depth now (m): the day's convective growth and the night's stable layer, or
	// boundary_layer_height with no sun to drive it.
	float get_boundary_layer_now() const { return boundary_layer_diurnal && sun_known ? cur_boundary_layer : boundary_layer_height; }
	float get_surface_heat_flux() const { return cur_surface_heat_flux; }
	// The equilibrium stable (night) boundary layer depth (m): 0.4 sqrt(u* L / f) (Zilitinkevich 1972, Nieuwstadt
	// 1981), at most the neutral 0.3 u* / f.
	static float stable_boundary_layer_depth(float p_ustar, float p_heat_flux, float p_coriolis, float p_air_kelvin);
	void set_wind_shear_aloft(float p_shear) { wind_shear_aloft = p_shear; }
	float get_wind_shear_aloft() const { return wind_shear_aloft; }
	// p_terrain: the terrain's speed-up, lee and turning at 10 m above the ground (false: as over flat ground).
	Vector2 get_mean_wind_at(Vector3 p_position, bool p_terrain = true) const;
	// The parts of get_wind_at() for solvers that filter the turbulence themselves (TreeWind3D):
	// the mean air velocity (log law, shelter, gust patches), the along-wind direction of the gust
	// frame and the gust standard deviation there (m/s, shelter included).
	void get_wind_parts(Vector3 p_position, float p_height_above_ground, Vector3 &r_mean, Vector2 &r_along, float &r_sigma) const;
	// The gust waves: per wave (k along, k across) in the base wind's frame (rad/m), amplitude per
	// unit sigma and phase; wave i drives axis i / GUSTS_PER_AXIS (along, across, vertical). The
	// pattern moves with the base wind, so a wave's frequency is k along times get_base_wind_speed().
	void get_gust_waves(LocalVector<Vector4> &r_waves) const;
	Vector2 get_base_wind_direction() const { return cur_wind_direction; }
	float get_base_wind_speed() const { return cur_wind_speed; }
	float get_rain_at(Vector3 p_position) const; // mm/h
	float get_cloud_cover_at(Vector3 p_position) const;
	void set_editor_preview(bool p_enable);
	bool is_editor_preview() const { return editor_preview; }
	Vector2 find_sun_behind_cloud(Vector3 p_eye, Vector3 p_view_dir, Vector2 p_heading_range_deg, Vector2 p_elevation_range_deg) const;
	// The high layer's cover (0..1) over a point: its patches and the storms' anvil shields.
	float get_high_cloud_cover_at(Vector3 p_position) const;
	float get_mid_cloud_cover_at(Vector3 p_position) const;
	float get_mid_cloud_optical_depth_at(Vector3 p_position) const;

	// Point lights in the clouds and cloud density effectors (docs/ideas/clouds.md). Ids from add_*; each set_*
	// re-places one. Effectors ride with the clouds' drift from where they were last placed.
	int add_cloud_light(Vector3 p_position, Color p_color, float p_energy, float p_reach);
	void set_cloud_light(int p_id, Vector3 p_position, Color p_color, float p_energy, float p_reach);
	void remove_cloud_light(int p_id);
	int get_cloud_light_count() const { return cloud_lights.size(); }
	// Towns lighting the clouds and the night air from below (skyglow; docs/ideas/skyglow.md): a disc of the given
	// radius on the ground at position, its lamps' total flux (lumens; about 1000 per inhabitant, Garstang 1986) and
	// colour temperature (K). Returns its id, or -1 when MAX_TOWNS are present.
	static Vector3 _town_color(float p_temperature);
	int add_town_light(Vector3 p_position, float p_radius, float p_lumens, float p_temperature = 2100.0f);
	void set_town_light(int p_id, Vector3 p_position, float p_radius, float p_lumens, float p_temperature);
	void remove_town_light(int p_id);
	int get_town_light_count() const { return town_lights.size(); }
	Array get_town_lights() const;
	// The towns' light on level ground at p_position (lux): under a town's own lamps their mean on the ground; outside,
	// what the sky sends back down of their upward light (a cloud base's reflection under cover, the air's much smaller
	// share under a clear sky). SkyClock adds it to the light the eye adapts to.
	float get_town_illuminance_at(Vector3 p_position) const;
	void set_town_ground_reflectance(float p_value);
	float get_town_ground_reflectance() const { return town_ground_reflectance; }
	void set_town_direct_share(float p_value);
	float get_town_direct_share() const { return town_direct_share; }
	Array get_cloud_lights() const;
	// WeatherLightning3D's flashes this frame (position, colour, energy, reach), for get_cloud_lights(): readers such
	// as water reflections see every light over the clouds in one list. Not marched by the clouds: the sky draws a
	// flash's glow at full resolution (WeatherSkyMaterial.set_lightning), where the half-resolution reprojected
	// clouds would smear a flash that lasts a few frames.
	void set_flash_cloud_lights(const Vector4 *p_flashes, int p_count, const Color &p_color, float p_reach);
	int add_cloud_effector(Vector3 p_position, float p_radius, float p_strength);
	void set_cloud_effector(int p_id, Vector3 p_position, float p_radius, float p_strength);
	void remove_cloud_effector(int p_id);
	int get_cloud_effector_count() const { return cloud_effectors.size(); }
	float get_cloud_effector_at(Vector3 p_position) const;
	void set_wave_clouds(bool p_enabled);
	bool is_wave_clouds() const { return wave_clouds; }
	void set_lake_effect_snow(bool p_enabled);
	bool is_lake_effect_snow() const { return lake_effect_snow; }
	void set_distant_shafts(bool p_enabled);
	bool is_distant_shafts() const { return distant_shafts; }
	void set_cloud_cover_map(bool p_enabled) { cloud_cover_map = p_enabled; }
	void set_sky_view_table(bool p_enabled);
	bool is_sky_view_table() const { return sky_view_table; }
	void set_cloud_cell_mask(bool p_enabled);
	bool is_cloud_cell_mask() const { return cloud_cell_mask; }
	void set_cloud_cell_table(bool p_enabled);
	bool is_cloud_cell_table() const { return cloud_cell_table; }
	void set_cloud_sky_vis(bool p_enabled);
	bool is_cloud_sky_vis() const { return cloud_sky_vis; }
	PackedStringArray get_sky_not_ready_reasons() const;
	bool is_cloud_cover_map() const { return cloud_cover_map; }
	// Lake-effect cloud at the point (0..1), as the sky draws it.
	float get_lake_effect_at(Vector3 p_position) const;
	// The open water crossed upwind of the point (km, fading inland), from the lake-effect field.
	float get_lake_fetch_at(Vector3 p_position) const;
	bool is_lake_effect_ready() const { return lake_effect.derived; }
	float get_mountain_wave_at(Vector3 p_position) const;
	float get_mountain_wave_velocity_at(Vector3 p_position) const;
	float get_wave_cloud_density_at(Vector3 p_position) const;
	Vector4 get_wave_cloud_slab() const { return wave_slab_now; }
	float get_cloud_type_at(Vector3 p_position) const;
	float get_wetness_at(Vector3 p_position) const; // 0..1
	float get_puddle_at(Vector3 p_position) const; // mm
	float get_cloud_density_at(Vector3 p_position) const; // extinction, 1/m
	float get_sun_visibility_at(Vector3 p_position) const; // 0..1, from the last cloud shadow bake

	// A read-only copy of the rain, cloud cover and cloud shadow with the parameters to sample them, for readers on
	// worker threads. Take it on the main thread. The arrays share the map's buffers (copy on write), so while a
	// snapshot is held each weather update copies them once. Its *_at() answer as get_rain_at(),
	// get_cloud_cover_at() and get_sun_visibility_at() did when it was taken.
	struct Snapshot {
		bool valid = false;
		bool origin_valid = false;
		int resolution = 0;
		float cell_size = 1.0f;
		Vector2i origin_cell;
		Vector<float> rain;
		Vector<float> cover;
		bool has_sun = false; // a sun light is set: the shadow bake, not the cover, dims the sun
		Vector3 shadow_axis_u;
		Vector3 shadow_axis_v;
		Vector2 shadow_corner; // with the cloud drift since the bake applied
		float shadow_size = 0.0f;
		int shadow_res = 0;
		Vector<float> shadow_values;
		float ground_height = 0.0f;
		float warm_nose_temperature = 0.0f;
		float warm_nose_base = 1000.0f;

		float rain_at(Vector3 p_position) const;
		// The rain share (liquid_share()) at a world height for the air there.
		float liquid_share_at(float p_celsius, float p_humidity, float p_world_height) const {
			return liquid_share(p_celsius, p_humidity, p_world_height - ground_height, warm_nose_temperature, warm_nose_base);
		}
		float cloud_cover_at(Vector3 p_position) const;
		float sun_visibility_at(Vector3 p_position) const;
	};
	Snapshot get_snapshot() const;

	// The weather contract (docs/ideas/world-contracts.md).
	float contract_air_temperature_at(const Vector3 &p_position) const override { return get_air_temperature_at(p_position); }
	float contract_air_humidity_at(const Vector3 &p_position) const override { return get_air_humidity_at(p_position); }
	Vector3 contract_wind_at(const Vector3 &p_position, float p_height_above_ground) const override { return get_wind_at(p_position, p_height_above_ground); }
	float contract_precipitation_at(const Vector3 &p_position) const override { return get_rain_at(p_position); }
	float contract_rain_share_at(const Vector3 &p_position) const override { return get_rain_share_at(p_position); }
	float contract_surface_wetness_at(const Vector3 &p_position) const override { return get_wetness_at(p_position); }
	float contract_puddle_at(const Vector3 &p_position) const override { return get_puddle_at(p_position); }
	float contract_contact_wetness_at(const Vector3 &p_position) const override { return get_contact_wetness_at(p_position); }
	void contract_add_contact_wetness(const Vector3 &p_position, float p_radius, float p_amount) override { add_contact_wetness(p_position, p_radius, p_amount); }
	float contract_sun_visibility_at(const Vector3 &p_position) const override { return get_sun_visibility_at(p_position); }
	float contract_canopy_closure_at(const Vector3 &p_position) const override { return get_canopy_closure_at(p_position); }
	float contract_frost_at(const Vector3 &p_position) const override { return get_frost_at(p_position); }
	float contract_rainfall_at(const Vector3 &p_position) const override { return get_rainfall_at(p_position); }
	float contract_orographic_factor_at(const Vector3 &p_position) const override { return get_orographic_factor_at(p_position); }
	float contract_snowfall_at(const Vector3 &p_position) const override { return get_snowfall_at(p_position); }
	float contract_smoke_at(const Vector3 &p_position) const override { return get_smoke_at(p_position); }
	float contract_smoke_concentration_at(const Vector3 &p_position) const override { return get_smoke_concentration_at(p_position); }
	float contract_dust_at(const Vector3 &p_position) const override { return get_dust_at(p_position); }
	float contract_dust_top_at(const Vector3 &p_position) const override { return get_dust_top_at(p_position); }
	float contract_dust_concentration_at(const Vector3 &p_position) const override { return get_dust_concentration_at(p_position); }
	float contract_obstacle_height_at(const Vector3 &p_position) const override { return get_obstacle_height_at(p_position); }
	float contract_obstacle_lee_at(const Vector3 &p_position) const override { return get_obstacle_lee_at(p_position); }
	float contract_fog_water_at(const Vector3 &p_position) const override { return get_fog_water_at(p_position); }
	float contract_fog_drip_at(const Vector3 &p_position) const override { return get_fog_drip_at(p_position); }
	float contract_sea_spray_at(const Vector3 &p_position) const override { return get_sea_spray_at(p_position); }
	float contract_salt_at(const Vector3 &p_position) const override { return get_salt_at(p_position); }
	float contract_canopy_water_at(const Vector3 &p_position) const override { return get_canopy_water_at(p_position); }
	float contract_glaze_at(const Vector3 &p_position) const override { return get_glaze_at(p_position); }
	Vector3 contract_rime_at(const Vector3 &p_position) const override { return get_rime_at(p_position); }
	float contract_valley_fog_top_at(const Vector3 &p_position) const override { return get_valley_fog_top_at(p_position); }
	float contract_ground_mist_at(const Vector3 &p_position) const override { return ground_mist ? _ground_mist_effective_amount() : -1.0f; }
	void contract_set_ground_mist_near(const Vector3 &p_centre, float p_radius) override { set_ground_mist_near(p_centre, p_radius); }
	float contract_canopy_wetness_at(const Vector3 &p_position) const override { return get_canopy_wetness_at(p_position); }
	float contract_canopy_drip_at(const Vector3 &p_position) const override { return get_canopy_drip_at(p_position); }
	float contract_ground_water_input_at(const Vector3 &p_position) const override { return get_ground_water_input_at(p_position); }
	Vector3 contract_mean_wind_at(const Vector3 &p_position) const override {
		const Vector2 m = get_mean_wind_at(p_position);
		return Vector3(m.x, 0.0f, m.y);
	}
	Vector3 contract_wind_aloft_at(const Vector3 &p_position, float p_altitude) const override {
		const Vector2 m = get_wind_aloft(p_position, p_altitude);
		return Vector3(m.x, 0.0f, m.y);
	}
	float contract_terrain_lee_at(const Vector3 &p_position) const override {
		return terrain_wind_enabled && is_terrain_wind_ready() && !Math::is_nan(get_terrain_ground_at(p_position)) ? get_terrain_lee_at(p_position) : NAN;
	}
	int contract_day_of_year() const override { return get_day_of_year(); }
	bool contract_season_climate(WeatherSeason::Climate &r_climate) const override {
		r_climate = _season_climate();
		return true;
	}
	Dictionary contract_season_at(const Vector3 &p_position, int p_day) const override;
	float contract_cloud_cover_at(const Vector3 &p_position) const override { return get_cloud_cover_at(p_position); }
	float contract_high_cloud_cover_at(const Vector3 &p_position) const override { return get_high_cloud_cover_at(p_position); }
	float contract_mid_cloud_cover_at(const Vector3 &p_position) const override { return get_mid_cloud_cover_at(p_position); }
	float contract_cloud_effector_at(const Vector3 &p_position) const override { return get_cloud_effector_at(p_position); }
	float contract_mountain_wave_at(const Vector3 &p_position) const override { return get_mountain_wave_at(p_position); }
	float contract_cloud_base_at(const Vector3 &p_position) const override { return WeatherClouds::base_at(_cloud_state(), Vector2(p_position.x, p_position.z)); }
	float contract_mountain_wave_velocity_at(const Vector3 &p_position) const override { return get_mountain_wave_velocity_at(p_position); }
	float contract_wave_cloud_density_at(const Vector3 &p_position) const override { return get_wave_cloud_density_at(p_position); }
	float contract_water_temperature() const override { return get_water_temperature(); }
	float contract_surface_temperature_at(const Vector3 &p_position) const override { return get_surface_temperature_at(p_position); }
	float contract_net_radiation_at(const Vector3 &p_position, float p_albedo) const override { return get_net_radiation_at(p_position, p_albedo); }
	float contract_ground_height_at(const Vector3 &p_position) const override {
		const float g = get_terrain_ground_at(p_position);
		return Math::is_finite(g) ? g : ground_height;
	}
	double contract_time_scale() const override { return time_scale; }

	void set_sky_clock(const NodePath &p_path);
	NodePath get_sky_clock() const { return sky_clock; }
	void set_season_day(int p_day);
	int get_season_day() const { return season_day; }
	void set_climate(const Ref<Resource> &p_climate);
	Ref<Resource> get_climate() const { return climate; }
	float get_season_anomaly() const { return season_anomaly; }
	void set_season_anomaly(float p_kelvin);
	int get_day_of_year() const;
	WeatherSeason::Climate get_season_climate() const { return _season_climate(); } // for C++ users (the ground's regrowth)
	Dictionary get_season();
	Dictionary get_season_at_height(float p_height) const;
	// The season on another day of the year (1-365) at the ground, for rates such as leaf fall.
	Dictionary get_season_on_day(int p_day) const;
	// Bakes the cloud shadow now and waits for it (normally it runs in the background).
	void update_cloud_shadow();
	double get_weather_time() const { return weather_time; }
	// For followers: how many times the base was snapped, whether the cells have been refreshed since
	// (a sample taken before reads the old state), and the weather seconds advance() has skipped.
	uint64_t get_snap_serial() const { return snap_serial; }
	bool are_cells_fresh_since_snap() const { return cells_serial > snap_cells_serial; }
	double get_advanced_time() const { return advanced_time; }

	Ref<Texture2D> get_wind_texture() const { return wind_texture; }
	Ref<Texture2D> get_state_texture() const { return state_texture; }
	Ref<Texture2D> get_gust_texture() const { return gust_texture; }
	Ref<Texture2D> get_cloud_shadow_texture() const { return shadow_texture; }
	Rect2 get_map_rect() const;

	// Rain (weather_rain.cpp). The share of the precipitation that falls as rain at a height (rain_fraction() of
	// get_air_temperature_at() and get_air_humidity_at()), and the
	// precipitation split by it: rain (mm/h) and snow (mm/h of water). One split for every reader: rain, snow,
	// wet cloth and hair, and the water bodies' rings.
	float get_rain_share_at(Vector3 p_position) const;
	float get_rainfall_at(Vector3 p_position) const;
	float get_snowfall_at(Vector3 p_position) const;
	// The canopy's water (Rutter's interception model on a reference canopy): water held on leaves (mm), how
	// wet they are (held over storage, 0..1), and the drainage dripping off them (mm/h, over the canopy's
	// cover), which carries on after the rain stops until the leaves are below storage.
	void set_canopy_water_enabled(bool p_enabled) { canopy_water_enabled = p_enabled; }
	bool is_canopy_water_enabled() const { return canopy_water_enabled; }
	void set_canopy_storage(float p_mm) { canopy_storage = CLAMP(p_mm, 0.05f, 10.0f); }
	float get_canopy_storage() const { return canopy_storage; }
	void set_canopy_free_throughfall(float p_share) { canopy_free_throughfall = CLAMP(p_share, 0.0f, 1.0f); }
	float get_canopy_free_throughfall() const { return canopy_free_throughfall; }
	float get_canopy_water_at(Vector3 p_position) const;
	float get_canopy_wetness_at(Vector3 p_position) const;
	float get_canopy_drip_at(Vector3 p_position) const;
	// Freezing rain: the warm layer aloft's peak (C, 0 none), the share of the precipitation it melts, and the glaze on
	// exposed twigs (mm of radial clear ice; WorldWeather.glaze_at, the rain map's alpha).
	void set_warm_nose_temperature(float p_celsius) { warm_nose_temperature = CLAMP(p_celsius, 0.0f, 15.0f); }
	float get_warm_nose_temperature() const { return warm_nose_temperature; }
	float get_warm_nose_melt() const;
	float get_glaze_at(Vector3 p_position) const;
	static float glaze_accretion_rate(float p_precip_mm_h, float p_wind_m_s);
	// Rime: supercooled cloud water freezing on what stands in the wind (rime on; WorldWeather.rime_at, the frost map's
	// blue and alpha).
	void set_rime(bool p_enabled);
	bool is_rime_enabled() const { return rime; }
	Vector3 get_rime_at(Vector3 p_position) const;
	static float rime_accretion_rate(float p_cloud_water, float p_wind_m_s, float p_celsius);
	void set_warm_nose_base(float p_height) { warm_nose_base = MAX(p_height, 0.0f); }
	float get_warm_nose_base() const { return warm_nose_base; }
	void set_ice_storm_glaze(float p_mm);
	float get_ice_storm_glaze() const { return ice_storm_glaze; }
	// The precipitation's phase under the warm layer, at p_height m above the map's ground with p_celsius air there:
	// the share reaching it liquid (the Jennings split as the floor), and in r_freezing the share landing liquid on
	// frozen surfaces. Snow melted aloft (get_warm_nose_melt()'s curve, the layer taken 1 km deep) refreezes to ice
	// pellets in a deep cold layer by Bourgouin's (2000) energies. One split for every reader.
	static float liquid_share(float p_celsius, float p_humidity, float p_height, float p_nose_celsius, float p_nose_base, float *r_freezing = nullptr);
	static float warm_nose_melt(float p_nose_celsius);
	float get_freezing_share_at(Vector3 p_position) const; // 0..1 of the precipitation
	// Cloud water at the ground (g/m3: 6.7 times the clouds' extinction per metre, droplets of 10 um effective radius)
	// where the terrain stands in the cloud, and the fog water the canopy drips onto the ground (mm/h).
	float get_fog_water_at(Vector3 p_position) const;
	float get_fog_drip_at(Vector3 p_position) const;
	void set_orographic_rain(bool p_enabled);
	bool is_orographic_rain_enabled() const { return orographic_rain; }
	float get_orographic_factor_at(Vector3 p_position) const;
	void set_cold_pools(bool p_enabled);
	bool is_cold_pools_enabled() const { return cold_pools; }
	void set_cold_pool_strength(float p_celsius) { cold_pool_strength = MAX(p_celsius, 0.0f); }
	float get_cold_pool_strength() const { return cold_pool_strength; }
	float get_cold_pool_at(Vector3 p_position) const;
	void set_sea_breezes(bool p_enabled);
	bool is_sea_breezes_enabled() const { return sea_breezes; }
	Vector2 get_sea_breeze_at(Vector3 p_position) const; // m/s at 10 m, the breeze's share of the mean wind
	void set_upslope_winds(bool p_enabled);
	bool is_upslope_winds_enabled() const { return upslope_winds; }
	int get_ridge_cloud_count() const;
	void set_late_frost(bool p_enabled);
	bool is_late_frost_enabled() const { return late_frost; }
	Vector3 get_leaf_frost_at(const Vector3 &p_position) const;
	void set_foehn_winds(bool p_enabled);
	bool is_foehn_winds_enabled() const { return foehn_winds; }
	Vector3 get_foehn_at(const Vector3 &p_position) const;
	void set_valley_winds(bool p_enabled);
	bool is_valley_winds_enabled() const { return valley_winds; }
	Vector3 get_valley_wind_at(const Vector3 &p_position) const;
	void set_drainage_winds(bool p_enabled);
	bool is_drainage_winds_enabled() const { return drainage_winds; }
	Vector3 get_drainage_wind_at(Vector3 p_position, float p_height_above_ground) const;
	void set_valley_fog(bool p_enabled);
	bool is_valley_fog_enabled() const { return valley_fog; }
	void set_valley_fog_density(float p_sigma) { valley_fog_density = MAX(p_sigma, 0.0f); }
	float get_valley_fog_density() const { return valley_fog_density; }
	void set_ground_mist(bool p_enabled) { ground_mist = p_enabled; }
	bool is_ground_mist_enabled() const { return ground_mist; }
	void set_ground_mist_density(float p_sigma) { ground_mist_density = MAX(p_sigma, 0.0f); }
	float get_ground_mist_density() const { return ground_mist_density; }
	void set_ground_mist_depth(float p_depth) { ground_mist_depth = MAX(p_depth, 0.0f); }
	float get_ground_mist_depth() const { return ground_mist_depth; }
	void set_ground_mist_pixel_distance(float p_distance) { ground_mist_pixel_distance = MAX(p_distance, 0.0f); }
	float get_ground_mist_pixel_distance() const { return ground_mist_pixel_distance; }
	void set_ground_mist_override(float p_amount) { ground_mist_override = MIN(p_amount, 1.0f); }
	float get_ground_mist_override() const { return ground_mist_override; }
	float get_ground_mist_amount() const { return _ground_mist_effective_amount(); }
	float get_ground_mist_at(Vector3 p_position) const; // 1/m, the mean over the banks
	float get_ground_mist_depth_at(Vector3 p_position) const; // m over the ground, the mean
	void set_ground_mist_near(Vector3 p_centre, float p_radius) { ground_mist_near = Vector4(p_centre.x, p_centre.y, p_centre.z, MAX(p_radius, 0.0f)); }
	float get_valley_fog_top_at(Vector3 p_position) const; // absolute height of the fog's top, -INF where none
	float get_valley_fog_depth_at(Vector3 p_position) const; // m over the ground
	void set_fog_drip(bool p_enabled) { fog_drip = p_enabled; }
	bool is_fog_drip_enabled() const { return fog_drip; }
	// Sea spray settling (mm/h of sea water), the spray's own wet film over the surface storage (0..1), and the
	// salt left on surfaces (g/m2). 0 outside the spray square.
	float get_sea_spray_at(Vector3 p_position) const;
	float get_spray_wetness_at(Vector3 p_position) const;
	float get_salt_at(Vector3 p_position) const;
	float get_salt_deposition_at(Vector3 p_position) const; // g/m2/h
	void set_sea_spray(bool p_enabled);
	bool is_sea_spray_enabled() const { return sea_spray; }
	void set_sea_spray_extent(float p_extent);
	float get_sea_spray_extent() const { return sea_spray_extent; }
	void set_sea_spray_resolution(int p_resolution);
	int get_sea_spray_resolution() const { return sea_spray_resolution; }
	Rect2 get_sea_spray_rect() const;
	void clear_salt();
	void set_wet_tracks(bool p_enabled);
	bool is_wet_tracks_enabled() const { return wet_tracks; }
	// The water a world_contact body carries on its feet or tread (0..1) and running off it (0..1).
	Vector2 get_body_water(Node *p_body) const;
	// The clay film it carries out of mud (m), pressed off print by print through WorldGround.track_mud.
	float get_body_mud(Node *p_body) const;
	// Steps the contact square and the bodies' wet and muddy tracks by p_seconds without a frame (benches move
	// bodies along a path faster than the renderer draws).
	void step_contact(float p_seconds);
	// The water reaching the ground (mm/h): a snowpack's runoff where one lies (set_surface_water_source), else the
	// rain at its liquid share. What WeatherRunoff3D routes.
	float get_ground_water_input_at(Vector3 p_position) const;
	// Rutter's drainage, D = Ds exp(b (C - S)) for C > 0, Ds 0.0014 mm/min, b 3.7 per mm (Rutter et al. 1975).
	static float canopy_drainage(float p_held_mm, float p_storage_mm);
	// The rain readers' map (weather_rain_map): precipitation (mm/h), canopy wetness, canopy drip (mm/h).
	Ref<Texture2D> get_rain_texture() const { return rain_texture; }

	WeatherMap3D();
	~WeatherMap3D();
};
