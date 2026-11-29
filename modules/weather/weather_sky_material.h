/**************************************************************************/
/*  weather_sky_material.h                                                */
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

#include "weather_clouds.h"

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
	static Ref<Shader> shared_shaders[4];
	static Ref<ImageTexture> atmo_transmittance_tex;
	static Ref<ImageTexture> atmo_multiscatter_tex;
	static Ref<ImageTexture> atmo_sky_irradiance_tex;
	// The bright stars (bright_stars_data.h) binned by cube-face cell: per entry a direction and illuminance
	// texel and a colour texel; per cell its first entry and count.
	static Ref<ImageTexture> star_data_tex;
	static Ref<ImageTexture> star_cells_tex;
	static void _bake_stars();

	bool cloud_reprojection = true;
	AtmosphereModel atmosphere_model = ATMOSPHERE_SCATTERING;
	RID cloud_shadow_map; // the last one given, so a moving corner does not rebind the texture
	RID cloud_light_grid; // likewise
	RID cloud_wave_field; // likewise
	RID cloud_lake_field; // likewise
	void _update_shader();
	void _update_atmosphere_textures();

protected:
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	// The storms' shafts and the lake-effect veils (GLSL), for the pass that draws them over the scene.
	static const char *get_shafts_glsl();
	// Sets the cloud uniforms straight on the material (not saved with it).
	void set_cloud_state(const WeatherClouds::State &p_state);

	// Clouds drawn a sixteenth of the pixels a frame at full resolution, the rest reprojected
	// (render_mode half_res_reprojection); off: every half resolution pixel every frame.
	void set_cloud_reprojection(bool p_enabled);
	bool is_cloud_reprojection_enabled() const;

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
};

VARIANT_ENUM_CAST(WeatherSkyMaterial::AtmosphereModel);
