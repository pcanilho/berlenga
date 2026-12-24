/**************************************************************************/
/*  weather_sky_material.h                                                */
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

#include "atmosphere.h"
#include "weather_clouds.h"

#include "core/object/worker_thread_pool.h"

#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

// Godot's physical sky with the weather map's clouds raymarched through it (Nubis, Frostbite; see
// docs/ideas/weather.md, step 3). The clouds are drawn in the half resolution pass, with fewer steps
// for the radiance map. A WeatherMap3D in the scene pushes its cloud state here; without one the
// sky shows the defaults. Path traced camera rays that miss see this shader, bounce rays its
// radiance map, so the clouds appear under path tracing as well.
class WeatherSkyMaterial : public ShaderMaterial {
	GDCLASS(WeatherSkyMaterial, ShaderMaterial);

public:
	enum AtmosphereModel {
		ATMOSPHERE_PHYSICAL_SKY, // PhysicalSkyMaterial's (Preetham-style), daylight only
		ATMOSPHERE_SCATTERING, // Hillaire 2020: any sun angle, twilight, two lights (atmosphere.h)
	};

private:
	// Reprojection on/off x atmosphere model.
	static Ref<Shader> shared_shaders[8];
	static Ref<ImageTexture> atmo_transmittance_tex;
	static Ref<ImageTexture> atmo_multiscatter_tex;
	static Ref<ImageTexture> atmo_sky_irradiance_tex;
	// The bright stars (bright_stars_data.h) binned by cube-face cell: per entry a direction and illuminance
	// texel and a colour texel; per cell its first entry and count.
	static Ref<ImageTexture> star_data_tex;
	static Ref<ImageTexture> star_cells_tex;
	static void _bake_stars();

	bool cloud_reprojection = true;
	bool cloud_merged_march = true;
	AtmosphereModel atmosphere_model = ATMOSPHERE_SCATTERING;
	// The textures last given: held, since the material reads them until the next ones come, up to a push (WeatherMap3D,
	// update_rate) after their maker let go of them. Kept too so that a moving corner does not rebind them.
	Ref<Texture2D> cloud_shadow_map;
	Ref<Texture3D> cloud_light_grid;
	Ref<Texture3D> cloud_light_grid_prev; // the bake fading out
	Ref<Texture3D> cloud_skip_grid;
	Ref<Texture2D> cloud_cover_map_a; // the cover map's two bakes (WeatherMap3D)
	Ref<Texture2D> cloud_cover_map_b;
	Ref<Texture2D> cloud_wave_field;
	Ref<Texture2D> cloud_lake_field;
	// Those it has let go of since: what copies the material's parameters each step (the cells' table, the shafts, the
	// sky-view table, the sky's visibility) still reads them if another push comes before its next copy.
	LocalVector<Ref<Texture>> replaced_textures;
	template <typename T>
	void _hold_texture(const StringName &p_sampler, Ref<T> &r_held, const Ref<T> &p_texture);
	int sent_storm_count = 0; // the storms the material was last given in full, slot by slot
	int sent_storm_id[WeatherClouds::MAX_STORMS] = {};
	void _send_cloud_motion(const WeatherClouds::State &p_state);
	void _update_shader();
	void _update_atmosphere_textures();
	// The multiple scattering and sky irradiance tables with the weather's aerosol in the air (set_aerosol), baked
	// on a worker (about half a second) when the haze changes by a tenth, the clean air's tables until then.
	struct AerosolBake {
		WeatherAtmosphere::Params params;
		Ref<Image> multiscatter;
		Ref<Image> sky_irradiance;
	};
	static void _bake_aerosol_tables(void *p_bake);
	void _poll_aerosol_bake();
	void _request_aerosol_tables(float p_scattering, float p_extinction, float p_height);
	Vector3 aerosol_tables_key; // scattering, extinction, height of the tables bound (0: the clean air's)
	Vector3 aerosol_tables_want;
	AerosolBake *aerosol_bake = nullptr;
	WorkerThreadPool::TaskID aerosol_task = WorkerThreadPool::INVALID_TASK_ID;
	Ref<ImageTexture> aerosol_multiscatter_tex;
	Ref<ImageTexture> aerosol_sky_irradiance_tex;

protected:
	void _validate_property(PropertyInfo &p_property) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	static void _bind_methods();

public:
	// The storms' shafts and the lake-effect veils (GLSL), for the pass that draws them over the scene.
	static const char *get_shafts_glsl();
	// Sets the cloud uniforms straight on the material (not saved with it).
	void set_cloud_state(const WeatherClouds::State &p_state);
	// Only what moves with the wind; the whole state when a storm has come or gone since it was last set.
	void set_cloud_motion(const WeatherClouds::State &p_state);

	// Clouds drawn a sixteenth of the pixels a frame at full resolution, the rest reprojected
	// (render_mode half_res_reprojection); off: every half resolution pixel every frame.
	void set_cloud_reprojection(bool p_enabled);
	bool is_cloud_reprojection_enabled() const;
	void set_cloud_merged_march(bool p_enabled);
	bool is_cloud_merged_march_enabled() const;

	void set_atmosphere_model(AtmosphereModel p_model);
	AtmosphereModel get_atmosphere_model() const;
	// The sun and the moon above the air (directions toward them, irradiance in light energy units), from
	// SkyClock; until set, the first directional light stands for the sun above the air.
	void set_atmosphere_lights(const Vector3 &p_sun_direction, const Vector3 &p_sun_irradiance, const Vector3 &p_moon_direction, const Vector3 &p_moon_irradiance);

	// The stars: p_celestial turns the J2000 equator frame (x to RA 0h, z to the north pole) into the world
	// (SkyClock.get_celestial_basis()); p_energy_per_lux turns their illuminance above the air into light energy.
	void set_star_sky(const Basis &p_celestial, float p_energy_per_lux);
	// The moon's angular diameter (radians), from its distance.
	void set_moon_angular_size(float p_radians);
	// The weather's aerosol haze past the froxel fog: extinction at the ground (1/m, 0 for none), its
	// single-scatter albedo, scale height (m), and where it starts along the eye's rays (the froxels' reach, m).
	void set_aerosol(float p_extinction, float p_albedo, float p_height, float p_from, float p_smoke_share = 0.0f);
	void set_sun_smoke(const Vector3 &p_transmittance);
	// The clouds' shadow for the sky's air: a map in the sun's plane (red: the beam's transmittance; green:
	// the diffuse), its axes (world), the corner of its square in that plane and its size (m). Without one
	// the shader marches the clouds toward the sun itself, coarser.
	void set_cloud_shadow_map(const Ref<Texture2D> &p_map, const Vector3 &p_axis_u, const Vector3 &p_axis_v, const Vector2 &p_corner, float p_size);
	// The clouds' light grid (WeatherMap3D): optical depth toward the sun past 64 m, a box p_size across from
	// p_corner (world x, z), p_y0 to p_y1 high. A null grid turns it off (the sky marches toward the sun itself).
	void set_cloud_light_grid(const Ref<Texture3D> &p_grid, const Vector2 &p_corner, float p_size, float p_y0, float p_y1);
	// The bake before the grid's last, still fading out with weight p_weight (null or 0: none).
	void set_cloud_light_grid_prev(const Ref<Texture3D> &p_grid, const Vector2 &p_corner, float p_size, float p_weight);
	void set_cloud_skip_grid(const Ref<Texture3D> &p_grid, const Vector2 &p_span);
	// Every copy of the material's parameters has been taken anew: the textures it let go of before are free to go.
	void release_replaced_textures();
	// The cover map (wc_cover_map): two bakes, each with the corners of its cover (stretched frame) and cluster
	// channels in the drifting frame, p_size across, blended p_blend toward b. Null textures turn it off.
	void set_cloud_cover_map(const Ref<Texture2D> &p_a, const Vector4 &p_a_rect, const Ref<Texture2D> &p_b, const Vector4 &p_b_rect, float p_size, float p_blend);
	// The mountain waves' displacement at four heights (WeatherMountainWaves), over the square at p_corner.
	void set_cloud_wave_field(const Ref<Texture2D> &p_field, const Vector2 &p_corner, float p_size, int p_texels);
	void set_cloud_lake_field(const Ref<Texture2D> &p_field, const Vector2 &p_corner, float p_size, int p_texels);

	// Lightning glowing in the clouds: up to four flashes, each a world position and its energy now.
	void set_lightning(const Vector4 *p_flashes, int p_count, const Color &p_color);

	// The ground's albedo round the camera, out to p_radius m (0: unknown), for the sky's lower hemisphere.
	void set_near_ground(const Color &p_albedo, float p_radius);

	// The sky material and environment a node's camera (or its world) draws with.
	static Ref<WeatherSkyMaterial> find_for(Node *p_node);
	static Ref<Environment> find_environment(Node *p_node);

	static void cleanup();

	WeatherSkyMaterial();
	~WeatherSkyMaterial();
};

VARIANT_ENUM_CAST(WeatherSkyMaterial::AtmosphereModel);
