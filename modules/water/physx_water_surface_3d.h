/**************************************************************************/
/*  physx_water_surface_3d.h                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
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

#include "water_body_contacts.h"
#include "water_contact_map.h"
#include "water_light_map.h"
#include "water_raster_reflections.h"
#include "water_settled_shader.h"
#include "water_solver.h"
#include "water_wake_solver.h"

#include "core/math/random_pcg.h"
#include "core/os/semaphore.h"
#include "core/os/spin_lock.h"
#include "core/os/thread.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h" // ShaderMaterial: get_water_material() returns it by Ref inline
#include "scene/resources/mesh.h" // Mesh: get_surface_mesh() returns it by Ref inline
#include "scene/resources/shader_replacement.h"
#include "servers/rendering/rendering_server_types.h"

#include "modules/world/world_contracts.h"

#include <atomic>

class Camera3D;
class MeshInstance3D;
class Material;
class Texture2DRD;
class Texture2D;
class Image;
class ImageTexture;
class DirectionalLight3D;
class ArrayMesh;
class GPUParticles3D;
class ParticleProcessMaterial;

// The real water surface node: owns a WaterSolver (ripple + FFT ocean
// layers), renders it via a plain child MeshInstance3D (a subdivided
// PlaneMesh + a spatial ShaderMaterial that samples the solver's height
// fields), and exposes the sample_height()/submit_sphere()/submit_impulse()
// API buoyant_body.gd (or anything else) talks to.
//
// WaterSolver runs on the SHARED main RenderingDevice (dispatched via the
// render thread, same as MPMFluidSolverGPU) and blits its height fields into
// real RD textures every step. Those textures are wrapped here with
// Texture2DRD (a real, already-public Godot class -- see
// scene/resources/texture_rd.h -- no vanilla-engine changes needed) and fed
// straight to the ShaderMaterial: zero-copy, no CPU round trip, the data
// never leaves the GPU. Set once after the solver becomes available, not
// re-created every frame -- Texture2DRD just wraps an RID by reference, so
// whatever the blit shaders write each step is what the material samples
// automatically.
//
// Buoyancy sampling (sample_height()) is a separate, second consumer of the
// same underlying data with very different needs (CPU-side, a few frames of
// staleness is fine, precision doesn't need to match the rendered mesh
// exactly) -- it still goes through the solver's CPU-cached
// get_height_grid()/get_ocean_height_grid() readback, refreshed periodically
// into a local array this node bilinearly samples. Kept deliberately
// separate from the zero-copy texture path above per the project plan's own
// note: two consumers, two different freshness/precision needs, one
// underlying simulation.
class PhysXWaterSurface3D : public Node3D, public WorldWaterProvider {
	GDCLASS(PhysXWaterSurface3D, Node3D);

	WaterBodyContacts body_contacts; // world_contact bodies push the ripples (docs/ideas/world-links.md)
	// White water round bodies breaking the surface (docs/ideas/water.md "White water round bodies in the water"):
	// a fine foam-only grid round the camera (the wake solver), fed by body_contacts, fading over foam_persistence.
	static constexpr float BODY_FOAM_SIZE = 48.0f;
	static constexpr int BODY_FOAM_CELLS = 192;
	float body_foam = 1.0f;
	WaterWakeSolver *body_foam_solver = nullptr;
	Ref<Texture2DRD> body_foam_texture;
	HashMap<int, WaterWakeSolver::Source> body_foam_sources;
	float body_foam_idle = 1e6f; // seconds since a body last churned foam in
	void _update_body_foam(double p_delta);
	void _clear_body_foam();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	enum NormalMode {
		// Exact normals and foam from the FFT's slopes, per pixel: smooth
		// crests at any mesh density (realistic).
		NORMAL_MODE_PER_PIXEL,
		// Finite differences of the displaced mesh, per vertex: shading
		// follows the mesh (faceted / stylized, and cheaper).
		NORMAL_MODE_PER_VERTEX,
	};
	enum WaveSpreading {
		// cos^2 about the wind with a weak back lobe (the first ocean).
		WAVE_SPREADING_COS2,
		// Donelan-Banner's measured sech^2 spreading (Horvath 2015's default), with his swell term.
		WAVE_SPREADING_DONELAN_BANNER,
		// Hasselmann et al. (1980)'s cos-2s(theta / 2) spreading, with the swell term.
		WAVE_SPREADING_HASSELMANN,
	};

	// When the surface advances: every physics tick (each tick posts the whole GPU step -- ripple solve, FFT, blits,
	// foam, readbacks), or once per rendered frame for all of that frame's ticks (the ripple layer still sub-steps
	// per tick with each tick's bodies; the rest runs once with the summed dt -- see WaterSolverGPU::rt_step).
	enum StepMode {
		STEP_MODE_PER_TICK,
		STEP_MODE_PER_FRAME,
	};
	void set_step_mode(StepMode p_mode);
	StepMode get_step_mode() const { return step_mode; }
	void set_ripple_rest_threshold(float p_threshold);
	float get_ripple_rest_threshold() const { return ripple_rest_threshold; }
	bool is_ripple_resting() const { return solver.is_ripple_resting(); }
	// physics/physx_3d/water/rest_when_unseen: true while the water rests, and what keeps it awake otherwise.
	bool is_resting() const { return awake_reason == nullptr; }
	String get_awake_reason() const { return awake_reason != nullptr ? String(awake_reason) : String(); }

	void set_domain_size(Vector2 p_size);
	Vector2 get_domain_size() const { return domain_size; }
	void set_grid_resolution(int p_n);
	int get_grid_resolution() const { return grid_resolution; }
	void set_depth(float p_depth);
	float get_depth() const { return depth; }
	// A river flowing in at p_at (world, its mouth) along p_direction: its
	// outflow spreads into this water as a plume. Called by PhysXRiver3D.
	void set_inflow(int64_t p_owner, const Vector3 &p_at, const Vector3 &p_direction, float p_width, float p_discharge);
	void clear_inflow(int64_t p_owner);
	// A river leaving at p_at (world, its sill, at world height p_crest) along p_direction (out of the lake):
	// the lake drains over the sill as a broad-crested weir, and its water converges on the outlet. Called by
	// PhysXRiver3D (source_lake).
	void set_outflow(int64_t p_owner, const Vector3 &p_at, const Vector3 &p_direction, float p_width, float p_crest, float p_coefficient);
	void clear_outflow(int64_t p_owner);
	// Broad-crested weir (Henderson 1966): m^3/s over a sill p_width wide under p_head of water.
	static float weir_discharge(float p_coefficient, float p_width, float p_head);
	void set_level_from_flows(bool p_enabled);
	bool get_level_from_flows() const { return level_from_flows; }
	void set_catchment_inflow(float p_discharge);
	float get_catchment_inflow() const { return catchment_inflow; }
	float get_rain_inflow() const { return rain_inflow; }
	void set_flood_peak_ratio(float p_ratio) {
		flood_peak_ratio = MAX(p_ratio, 1.0f);
		_flood_marks_update();
	}
	float get_flood_peak_ratio() const { return flood_peak_ratio; }
	void set_flood_peak_day(int p_day) { flood_peak_day = CLAMP(p_day, 0, 364); }
	int get_flood_peak_day() const { return flood_peak_day; }
	void set_storm_wave_ratio(float p_ratio) { storm_wave_ratio = MAX(p_ratio, 1.0f); }
	float get_storm_wave_ratio() const { return storm_wave_ratio; }
	void set_storm_day(int p_day) { storm_day = CLAMP(p_day, 0, 364); }
	int get_storm_day() const { return storm_day; }
	// The 2% exceedance run-up (m above the still level) of waves p_height (m, offshore) and p_period (s) on a beach of
	// slope p_slope (rise over run): Stockdon, Holman, Howd and Sallenger (2006).
	static float wave_runup(float p_height, float p_period, float p_slope);
	// The last flood's high-water mark over a world point in a lake's domain (level_from_flows with an outlet): x the
	// level (m, world), y the days since its peak, zw zero (still water); (-INF, -1, 0, 0) elsewhere.
	Vector4 get_high_water_at(const Vector3 &p_world_pos) const;
	float get_outflow_discharge() const;
	void set_water_level(float p_level);
	float get_water_level() const { return water_level; }
	// Tide (docs/ideas/water.md "Tide"): the astronomical tide by harmonic prediction from a tide gauge's five largest
	// constituents (M2, S2, N2 semidiurnal; K1, O1 diurnal), sum f H cos(V + u - g), at the time of the weather's
	// SkyClock (no clock: the mean level). Amplitudes H (m) and Greenwich phase lags g (deg) are the gauge's harmonic
	// constants; the defaults are NOAA CO-OPS station 8443970, Boston (5-year vector average 2015-2019). The level
	// moves the drawn surface, the shore waves, swash, foam band and wet sand without a rebuild.
	enum TideConstituent {
		TIDE_M2,
		TIDE_S2,
		TIDE_N2,
		TIDE_K1,
		TIDE_O1,
		TIDE_CONSTITUENTS,
	};
	void set_tide_enabled(bool p_enabled);
	bool get_tide_enabled() const { return tide_enabled; }
	void set_tide_amplitude(int p_constituent, float p_m);
	float get_tide_amplitude(int p_constituent) const;
	void set_tide_phase(int p_constituent, float p_deg);
	float get_tide_phase(int p_constituent) const;
	// The tide (m above the mean level) at a Julian day (UT), and the one the surface stands at now.
	float get_tide_at_julian_day(double p_jd_ut) const;
	float get_tide_height() const { return tide_applied; }
	static float tide_height(double p_jd_ut, const float *p_amplitudes, const float *p_phases_deg);
	void set_damping(float p_damping);
	float get_damping() const { return damping; }
	void set_ripple_amplitude(float p_amplitude);
	float get_ripple_amplitude() const { return ripple_amplitude; }

	void set_ocean_grid_resolution(int p_n);
	int get_ocean_grid_resolution() const { return ocean_grid_resolution; }
	void set_ocean_domain_size(Vector2 p_size);
	Vector2 get_ocean_domain_size() const { return ocean_domain_size; }
	void set_wind_speed(float p_speed);
	float get_wind_speed() const { return wind_speed; }
	void set_wind_direction(Vector2 p_dir);
	Vector2 get_wind_direction() const { return wind_direction; }
	void set_wave_amplitude(float p_amp);
	float get_wave_amplitude() const { return wave_amplitude; }
	// Wave cascades: 1 = the one FFT tile of ocean_domain_size; more add larger
	// tiles (each wave_cascade_ratio times the last) carrying the longer waves,
	// each its own band of the spectrum, so the sea has swell and chop together
	// without visible tiling.
	static constexpr int MAX_WAVE_CASCADES = 4;
	~PhysXWaterSurface3D();
	void set_wave_cascades(int p_count);
	int get_wave_cascades() const { return wave_cascades; }
	// Detail waves: a small FFT tile carrying the short waves (down to about 8 cm) the finest cascade's grid
	// cannot, for the per-pixel normals only; faded out by each pixel's footprint, its slope variance going to
	// the roughness instead (Bruneton, Neyret and Holzschuch 2010). docs/ideas/water.md "Ocean detail".
	void set_detail_waves(bool p_enabled);
	bool get_detail_waves() const { return detail_waves; }
	Vector2 get_detail_wave_tile() const;
	float get_detail_slope_variance() const;
	void set_wave_cascade_ratio(float p_ratio);
	float get_wave_cascade_ratio() const { return wave_cascade_ratio; }
	void set_wave_tile_breakup(bool p_enabled);
	bool get_wave_tile_breakup() const { return wave_tile_breakup; }
	// Tile size of cascade i (0 = ocean_domain_size).
	Vector2 get_wave_cascade_size(int p_index) const;
	// Shore waves (docs/ideas/water.md "Step 5b"): swell that turns with the
	// depth contours, steepens and breaks on the beach -- two wave trains whose
	// crests follow a phase field solved over the seabed (ray theory), heights
	// from energy flux (shoaling) capped at breaking (H = 0.78 h).
	void set_shore_waves(bool p_enabled);
	bool get_shore_waves() const { return shore_waves; }
	void set_shore_wave_height(float p_height);
	float get_shore_wave_height() const;
	void set_shore_wave_period(float p_period);
	float get_shore_wave_period() const;
	void set_shore_wave_direction(Vector2 p_direction);
	Vector2 get_shore_wave_direction() const { return shore_wave_direction; }
	// How strongly plunging breakers curl over (0 = none, the crests only
	// steepen and spill). Whether a beach plunges at all comes from its slope.
	void set_shore_wave_curl(float p_curl);
	float get_shore_wave_curl() const { return shore_wave_curl; }
	void set_shore_wave_groups(float p_groups);
	float get_shore_wave_groups() const { return shore_wave_groups; }
	// Spray thrown from plunging lips (Ihmsen et al. 2012 potentials): droplets
	// leave the lip's edge and splash up where it lands on the water ahead.
	void set_shore_spray(bool p_enabled);
	bool get_shore_spray() const { return shore_spray; }
	// Most spray droplets alive at once.
	void set_shore_spray_amount(int p_amount);
	int get_shore_spray_amount() const { return shore_spray_amount; }
	// Spray torn off breaking crests by the wind (spume, Andreas 1998): droplets leave the open sea's crests
	// where the surface folds (the whitecap test) once the wind passes about 9 m/s, more with the wind, and
	// fly downwind. Drawn like the surf's spray, near the camera. crest_spray_amount: droplets alive at most.
	// Waves reflected off steep faces (method of images, up to this reflection coefficient on a vertical face; 0 =
	// none) and sheltered behind them (Sommerfeld half-plane diffraction, Penney and Price 1952), near the camera over
	// the rock contact map. docs/ideas/water.md "Waves reflected off cliffs, sheltered behind stacks".
	void set_wave_reflection(float p_coefficient);
	float get_wave_reflection() const { return wave_reflection; }
	void set_wave_shelter(bool p_enabled);
	bool get_wave_shelter() const { return wave_shelter; }
	void set_impact_spray(bool p_enabled);
	bool get_impact_spray() const { return impact_spray; }
	void set_impact_spray_amount(int p_amount);
	int get_impact_spray_amount() const { return impact_spray_amount; }
	// Droplets a second thrown up the faces at the last update (for tests and profiling).
	float get_impact_spray_rate() const { return impact_spray_rate; }
	void set_crest_spray(bool p_enabled);
	bool get_crest_spray() const { return crest_spray; }
	void set_crest_spray_amount(int p_amount);
	int get_crest_spray_amount() const { return crest_spray_amount; }
	// Droplets a second leaving the crests at the last update (for tests and profiling).
	float get_crest_spray_rate() const { return crest_spray_rate; }
	// Torn spray sheets (docs/ideas/water.md "Torn spray sheets"): from a near-gale, thin sheets of water the wind
	// tears off the folding crests, flying downwind and tearing apart; geometry rebuilt each tick, so the path
	// tracer sees them. crest_sheet_amount: sheets alive at most.
	void set_crest_sheets(bool p_enabled);
	bool get_crest_sheets() const { return crest_sheets; }
	void set_crest_sheet_amount(int p_amount);
	int get_crest_sheet_amount() const { return crest_sheet_amount; }
	int get_crest_sheet_count() const { return (int)sheets.size(); }
	// The last breaker build: crest points, lip vertices and triangles, the
	// spray rate (droplets/s) and the CPU time it took (ms).
	Dictionary get_breaker_stats() const;
	// Extra room around the surface before it is culled, for a material displacing it further than the waves.
	void set_cull_margin(float p_margin);
	float get_cull_margin() const { return cull_margin; }
	// How far the wind has blown over open water, in meters (JONSWAP): sets
	// how tall and long the wind waves get. 0 = auto: the surface_mesh
	// footprint's longest side for enclosed water, a fully developed open sea
	// otherwise.
	void set_wave_spreading(WaveSpreading p_spreading);
	WaveSpreading get_wave_spreading() const { return wave_spreading; }
	// Remote swell (docs/ideas/water.md "Remote swell"): long waves from a distant storm on top of the local wind sea,
	// with their own significant height (m, 0 = none), peak period (s) and the direction they travel (world xz, not
	// tied to the wind), so open seas carry two crossing wave systems. Open sea only: enclosed water (a surface_mesh)
	// gets none.
	void set_swell_height(float p_height);
	float get_swell_height() const { return swell_height; }
	void set_swell_period(float p_period);
	float get_swell_period() const { return swell_period; }
	void set_swell_direction(Vector2 p_direction);
	Vector2 get_swell_direction() const { return swell_direction; }
	void set_swell(float p_swell);
	float get_swell() const { return swell; }
	void set_fetch(float p_fetch);
	float get_fetch() const { return fetch; }
	// The fetch actually in use (resolves the 0 = auto case).
	float get_effective_fetch() const;
	// Tessendorf horizontal displacement: pulls the surface toward the
	// ocean waves' crests so they sharpen and the troughs flatten. 0 = pure
	// height field. Where it folds the surface (its Jacobian drops toward
	// zero) the default material draws whitecap foam.
	void set_choppiness(float p_choppiness);
	float get_choppiness() const { return choppiness; }
	// Which the built-in (and a compatible custom) material uses; sets its
	// per_pixel_normals uniform.
	void set_normal_mode(NormalMode p_mode);
	NormalMode get_normal_mode() const { return normal_mode; }
	// Whitecap foam: injected where the choppy displacement folds the surface
	// (area Jacobian below foam_threshold -- 1 = unsqueezed, 0 = folding over)
	// and fading with a time constant of foam_persistence seconds, so crests
	// leave streaks behind. Lower threshold = fewer whitecaps.
	// Off = no whitecap foam at all (a pool, a sheltered pond).
	void set_foam_enabled(bool p_enabled);
	bool get_foam_enabled() const { return foam_enabled; }
	void set_foam_threshold(float p_threshold);
	float get_foam_threshold() const { return foam_threshold; }
	// Whitecap cover from the wind (on by default): the threshold is steered
	// each step so the share of sea under foam follows the measured law of
	// Monahan and O'Muircheartaigh (1980), W = 3.84e-6 U^3.41 (about 1% at
	// 10 m/s, 3% at 14 m/s, none below ~3 m/s), times whitecap_cover_scale.
	// foam_threshold is then only the starting point. Off = the fixed
	// foam_threshold, as before.
	void set_whitecap_auto(bool p_auto);
	bool get_whitecap_auto() const { return whitecap_auto; }
	void set_whitecap_cover_scale(float p_scale);
	float get_whitecap_cover_scale() const { return whitecap_cover_scale; }
	// The cover the wind asks for (0..1) and the cover measured on the
	// foam grids at the last readback (-1 before the first one).
	float get_whitecap_target_cover() const;
	float get_whitecap_cover() const { return whitecap_measured; }
	// The threshold in use (foam_threshold, or the steered one).
	float get_effective_foam_threshold() const { return _live_foam_threshold(); }
	void set_foam_persistence(float p_seconds);
	float get_foam_persistence() const { return foam_persistence; }
	// Shore foam: waves arriving over water shallower than this (meters,
	// from the seabed) leave a foamy sheet at the waterline. 0 = none.
	void set_shore_foam_band(float p_depth);
	float get_shore_foam_band() const { return shore_foam_band; }
	// Rock contact foam (docs/ideas/water.md "Rock contact foam"): a ring of white water where the sea meets a
	// steep face -- a stack, a boulder, a cliff foot -- contact_foam_width wide, widening as each crest arrives,
	// and wash over rock tops up to contact_foam_depth under the surface. Read from a top-down map of the static
	// bodies in contact_foam_mask over contact_foam_extent round the camera (rays, re-measured as it moves).
	// Gentle beaches are left to the shore foam.
	void set_contact_foam(bool p_enabled);
	bool get_contact_foam() const { return contact_foam; }
	void set_contact_foam_mask(uint32_t p_mask);
	uint32_t get_contact_foam_mask() const { return contact_foam_mask; }
	void set_contact_foam_width(float p_width);
	float get_contact_foam_width() const { return contact_foam_width; }
	void set_contact_foam_strength(float p_strength);
	float get_contact_foam_strength() const { return contact_foam_strength; }
	void set_contact_foam_depth(float p_depth);
	float get_contact_foam_depth() const { return contact_foam_depth; }
	void set_contact_foam_extent(float p_extent);
	float get_contact_foam_extent() const { return contact_foam_extent; }
	void remeasure_contact_foam();
	// Cells of the last map with a contact ring on the water, and the rays it took (benches, tests).
	int get_contact_foam_cells() const { return contact_map.get_map().contact_cells; }
	int get_contact_foam_rays() const { return contact_map.get_map().rays; }
	// True once the map is measured, including the second measure after the start (benches wait for it), or the water
	// lies too far from the camera to need one.
	bool is_contact_foam_ready() const { return contact_settle_ticks == 0 && !contact_map.is_busy() && (contact_away || (contact_shown && !contact_dirty)); }
	// The surface is drawn, with the shader it keeps unless a setting changes.
	bool is_shader_ready() const;
	void set_open_sea_beyond(bool p_open);
	// Wind / direction / height / fetch at once — ONE in-place spectrum update (no rebuild once built).
	void set_sea_state(float p_wind_speed, Vector2 p_wind_direction, float p_wave_amplitude, float p_fetch);
	// Take wind speed and direction from the WeatherMap3D, with duration-limited wave growth.
	void set_follow_weather(bool p_enabled);
	bool get_follow_weather() const { return follow_weather; }
	void recenter(Vector3 p_world_position);
	void remeasure_seabed();
	bool get_open_sea_beyond() const { return open_sea_beyond; }
	// Shore foam moves with the water: each crest pushes it up the beach and
	// the backwash drags it back out, plus this steady seaward undertow (m/s)
	// that slides it back into the water over time.
	void set_shore_undertow(float p_speed);
	float get_shore_undertow() const { return shore_undertow; }
	// Swash: the biggest arriving waves run up the dry sand as a thin film,
	// at most this high (m above still water; 0 = none), then slide back
	// down at swash_drain_speed (m/s, vertical). Sand the water has covered
	// stays dark and glossy, drying over wet_sand_dry_time seconds. Only
	// shows where the depth varies (seabed_from_floor).
	void set_swash_run_up(float p_height);
	float get_swash_run_up() const { return swash_run_up; }
	void set_swash_drain_speed(float p_speed);
	float get_swash_drain_speed() const { return swash_drain_speed; }
	void set_wet_sand_dry_time(float p_seconds);
	float get_wet_sand_dry_time() const { return wet_sand_dry_time; }
	// Wet sand, rocks and props where the sea reached, kept by the weather's contact wetness (WeatherMap3D) and
	// drying with the weather: what the swash wetted along the shore, still water shallower than half a metre.
	void set_contact_wetness(bool p_enabled);
	bool get_contact_wetness() const { return contact_wetness; }

	// Optional shape: any flat mesh whose X/Z footprint (node-local) is the
	// water's outline -- a disc, a kidney bean, a lake with an island. When
	// set, the ripple grid is fitted to its bounds (domain_size is ignored),
	// cells outside it are dry land that waves reflect off, and the rendered
	// surface is the footprint resampled into an even grid clipped to its
	// outline. Unset = the square domain_size / ocean_domain_size plane.
	void set_surface_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_surface_mesh() const { return surface_mesh; }

	// Seabed: when on, each ripple cell's still-water depth is measured once
	// on the first physics tick by a ray straight down onto static bodies in
	// seabed_collision_mask. Waves then travel at the local shallow-water
	// speed, cells where the seabed is above the water are dry shore, and
	// the ocean chop fades out over the shallows. Off = the constant depth.
	void set_seabed_from_floor(bool p_enabled);
	bool get_seabed_from_floor() const { return seabed_from_floor; }
	void set_seabed_collision_mask(uint32_t p_mask);
	uint32_t get_seabed_collision_mask() const { return seabed_collision_mask; }
	// How far above the water the seabed rays start (m): under a roof (a cave) keep it below the roof.
	void set_seabed_probe_height(real_t p_height);
	real_t get_seabed_probe_height() const { return seabed_probe_height; }
	// A terrain with holes (TerrainGenerator3D: is_hole, get_height, signal holes_changed): where a seabed ray
	// falls through a hole (a cave mouth) onto nothing, the terrain's own height closes it, so the sea never shows
	// through an open hole above the waterline; a static floor under the hole (a sea cave's) is used as it is.
	// The seabed is measured again when holes change over the water.
	void set_terrain_source(const NodePath &p_path);
	NodePath get_terrain_source() const { return terrain_source; }
	// Water shallower than this fades the ocean chop out, to none at the
	// waterline.
	void set_shallow_fade_depth(float p_depth);
	float get_shallow_fade_depth() const { return shallow_fade_depth; }

	// Side length (m) of the rendered surface, centered on the simulation.
	// Past the simulated square the FFT ocean tiles seamlessly (it's
	// periodic) and the ripples settle to still water, so open water can run
	// to the horizon; vertex spacing grows with distance. 0 = just the
	// simulated square. Ignored with a surface_mesh.
	void set_render_extent(float p_extent);
	float get_render_extent() const { return render_extent; }
	// Mesh cells per ocean grid cell (1-4). Finer meshes resolve the shape
	// of breaking and plunging waves (about 0.1 m cells for a 1 m breaker);
	// the vertex and path tracing costs grow with the square.
	void set_mesh_detail(int p_detail);
	int get_mesh_detail() const { return mesh_detail; }
	// Open sea (render_extent): the vertex spacing at the camera, growing 8% a ring until it reaches the even core's spacing
	// (docs/ideas/water.md "Camera-centred water mesh"); 0 = the old even core over the simulated square.
	void set_near_mesh_step(float p_step);
	float get_near_mesh_step() const { return near_mesh_step; }

	void set_water_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_water_material() const { return water_material; }
	// A measured water type (water_types.h) written into the material's medium; 0 = Custom, the material's own.
	void set_water_type(int p_type);
	int get_water_type() const { return water_type; }
	float get_water_sighting_range() const;

	// Light-space caustics: a direct RenderingDevice draw pass that projects
	// refracted surface-grid samples into a texture, without a SubViewport.
	// The camera under water (raster): a full screen fog pass under the surface, the image split at the
	// water line, and the surface drawn from below (Snell's window, total internal reflection). Only
	// while the camera is near the water. The path tracer needs nothing: it finds the camera's medium.
	// Raster only: the surface mirrors the sky and the sun's glitter by the Fresnel term, as the path tracer
	// sees it. Off = the old unlit tint.
	void set_raster_reflections(bool p_enabled);
	bool get_raster_reflections() const { return raster_reflections; }
	void set_underwater_enabled(bool p_enabled);
	bool get_underwater_enabled() const { return underwater_enabled; }
	void set_underwater_meniscus(float p_strength);
	float get_underwater_meniscus() const { return underwater_meniscus; }
	// Light shafts through the waves in raster's view from under the water (needs caustics_enabled).
	void set_underwater_caustic_shafts(bool p_enabled);
	bool get_underwater_caustic_shafts() const { return underwater_caustic_shafts; }
	// True while the active camera is under the surface (as the last frame drew it).
	bool is_camera_underwater() const { return underwater_camera_below; }

	// The sunlight the surface mirrors onto hulls, walls and undersides beside it (WaterLightMap).
	void set_reflected_light_enabled(bool p_enabled);
	bool is_reflected_light_enabled() const { return reflected_light_enabled; }
	void set_reflected_light_energy(float p_energy) { reflected_light_energy = MAX(p_energy, 0.0f); }
	float get_reflected_light_energy() const { return reflected_light_energy; }
	void set_caustics_enabled(bool p_enabled);
	bool get_caustics_enabled() const { return caustics_enabled; }
	void set_caustics_sun_direction(Vector3 p_direction);
	Vector3 get_caustics_sun_direction() const { return caustics_sun_direction; }
	void set_caustics_reference_depth(float p_depth);
	float get_caustics_reference_depth() const { return caustics_reference_depth; }
	void set_foam_shade(float p_shade) { foam_shade = CLAMP(p_shade, 0.0f, 1.0f); }
	float get_foam_shade() const { return foam_shade; }
	// The resulting texture -- assign it to a floor material's albedo/
	// emission using get_caustics_light_right(), get_caustics_light_up(),
	// get_caustics_origin(), and get_caustics_half_extent() as projection
	// metadata. Null until caustics_enabled and the node has built.
	Ref<Texture2D> get_caustics_texture() const;
	Vector3 get_caustics_light_right() const { return solver.get_caustics_light_right(); }
	Vector3 get_caustics_light_up() const { return solver.get_caustics_light_up(); }
	Vector3 get_caustics_origin() const { return solver.get_caustics_origin(); }
	float get_caustics_half_extent() const { return solver.get_caustics_half_extent(); }
	// Period of the caustics (the ocean tile): see WaterSolver::get_caustics_tile_size().
	Vector2 get_caustics_tile_size() const { return solver.get_caustics_tile_size(); }

	// CPU-side, safe every physics tick -- bilinear samples of the last
	// texture refresh (see _refresh_textures()'s throttle), summed across
	// both layers (ripple + ocean), matching what the rendered mesh shows.
	// Returns -INF over dry cells when a surface_mesh is set.
	float sample_height(Vector3 p_world_pos) const;
	// The water contract (WorldWater): this water's surface, -INF where it has none.
	float contract_water_height_at(const Vector3 &p_position) const override;
	Vector4 contract_water_high_water_at(const Vector3 &p_position) const override { return get_high_water_at(p_position); }
	float contract_water_high_water_top() const override;
	void contract_water_disturb(uint64_t p_owner, const Vector3 &p_position, float p_radius, float p_strength) override;
	void contract_water_clear(uint64_t p_owner) override;
	void contract_water_impulse(const Vector3 &p_position, float p_radius, float p_strength) override;
	void contract_water_wave(const Vector3 &p_position, const Vector3 &p_direction, float p_height, float p_period, float p_width) override { submit_wave(p_position, p_direction, p_height, p_period, p_width); }
	Vector2 contract_water_sediment_at(const Vector3 &p_position) const override { return sample_depth(p_position) > 0.0f ? sediment : Vector2(); }
	// Breaking waves for sea spray (WorldWater.breaking_at): the surf zone, where the shore swell is taller than
	// about 0.78 of the still depth (saturated surf, Thornton and Guza 1982), breaks at 0.78 d; open water gives its
	// whitecap cover times the wind sea's significant height (4 sigma).
	float contract_water_breaking_at(const Vector3 &p_position) const override;
	void contract_water_add_sediment(const Vector3 &p_position, float p_mineral_kg_s, float p_ash_kg_s) override;
	void contract_water_add_sediment_mass(const Vector3 &p_position, float p_mineral_kg, float p_ash_kg) override;
	// The body's suspended load (kg/m3: x mineral, y ash), well mixed; it settles out over hours to days.
	Vector2 get_sediment() const { return sediment; }
	void set_sediment(const Vector2 &p_kg_m3);
	float get_water_volume() const; // m3 over the still-water depths
	// The same, leaving out one wake (a boat's buoyancy reading the water
	// under it shouldn't sink into its own wake's dip).
	float sample_height_excluding_wake(Vector3 p_world_pos, ObjectID p_wake) const;
	// Script-side: the wake as a node (null leaves nothing out).
	float _sample_height_excluding_wake_bind(Vector3 p_world_pos, Object *p_wake) const;
	// How fast the ripple + ocean surface rises (m/s, negative falling) above a point, from the last two readbacks.
	// Wakes are left out. 0 over dry cells and until two readbacks have landed.
	float sample_vertical_speed(Vector3 p_world_pos) const;
	// Moving wake grids (PhysXWaterWake3D): up to MAX_WAKES are drawn and
	// sampled. register_wake() returns a slot (-1 when full).
	static constexpr int MAX_WAKES = 4;
	int register_wake(ObjectID p_wake);
	void unregister_wake(int p_slot);
	// The wake's height texture and its rect (xy world xz corner, z side, w
	// shore-grid fade 0..1).
	void set_wake_slot(int p_slot, const Ref<Texture2D> &p_height, const Vector4 &p_rect);
	// False outside the surface_mesh footprint (always true without one).
	bool is_wet(Vector3 p_world_pos) const;
	// Water depth (m) at a world position: the surface as drawn (sample_height) over the measured seabed (or the
	// constant depth without one); <= 0 on dry ground.
	float sample_depth(Vector3 p_world_pos) const;
	// The swash on the shore at a world position: x the run-up film on the beach (m of water over ground above still
	// water, 0 past the run-up and below still water), y the wet sand
	// (0..1, 1 under water and where the run-up reached, fading as it dries). Read back from the GPU every 8th
	// water step (about 0.13 s behind), asked for from the first call on; zero until the first readback.
	Vector2 sample_swash(Vector3 p_world_pos) const;

	// Flow (docs/ideas/water.md step 3b): a current in m/s. With a measured
	// seabed (seabed_from_floor, or a surface_mesh footprint) the flow over
	// the simulated square is solved once round dry ground and rocks (a
	// depth-weighted stream function), so it goes round them, speeds up
	// through narrows and slows in the shallows; past the square, and
	// without a seabed, it is the current everywhere. The waves and foam are
	// carried along it (two-phase flow), and PhysXBuoyancy3D drags floaters
	// with it.
	void set_current(Vector2 p_current);
	Vector2 get_current() const { return current; }
	// Seconds one flow phase lasts before it restarts: longer = waves carried
	// further before they blend back (more stretch), shorter = more blending.
	void set_flow_period(float p_period);
	float get_flow_period() const { return flow_period; }
	// The water's velocity at a world position (m/s, horizontal), as the
	// surface is drawn: zero over dry ground.
	Vector3 sample_flow(Vector3 p_world_pos) const;
	// The solved flow over the simulated square (RG: m/s along world X and Z);
	// null without a seabed or current.
	Ref<Texture2D> get_flow_texture() const;
	// Live flow (docs/ideas/water.md step 3c): the local water square runs the
	// shallow-water equations on top of the baked flow, so rocks and banks
	// shed wakes and eddies and floaters feel them. Off = the baked flow only,
	// and the square only ripples.
	void set_live_flow(bool p_enabled);
	bool is_live_flow() const { return live_flow; }
	// How strongly dry ground slows the flow running along it (1/s): what
	// makes rocks shed eddies. 0 = slippery walls.
	void set_wall_friction(float p_friction);
	float get_wall_friction() const { return wall_friction; }
	// White water the live flow makes where it runs fast (rapids, chutes)
	// and shears (wakes, eddies, the edges of a jet); 0 = none. It is carried
	// with the water and fades over flow_foam_persistence seconds.
	void set_flow_foam(float p_strength);
	float get_flow_foam() const { return flow_foam; }
	void set_flow_foam_persistence(float p_seconds);
	float get_flow_foam_persistence() const { return flow_foam_persistence; }
	// Also where the live water runs into things: convergence, and the pillow on a rock's upstream face.
	// White water where a body breaks the surface fast for its width (Froude-gated; slow wading makes none):
	// per second at full churn, 0 = none. docs/ideas/water.md "White water round bodies in the water".
	void set_body_foam(float p_rate);
	float get_body_foam() const { return body_foam; }
	void set_flow_foam_impact(bool p_enabled);
	bool get_flow_foam_impact() const { return flow_foam_impact; }
	// The live window's waves and foam carried along the flow's real paths (advected coordinates), not straight
	// along the local velocity: they go round eddies instead of smearing.
	void set_live_advected_ripples(bool p_enabled);
	bool get_live_advected_ripples() const { return live_advected_ripples; }
	// The live flow's velocity at cell centres (RG m/s, B flow foam), or null when off.
	Ref<Texture2D> get_live_flow_texture() const;
	// Solves the flow again (after the seabed or the current changed; done
	// automatically for both).
	void rebake_flow();

	void submit_sphere(int p_owner, Vector3 p_world_pos, float p_radius, float p_strength = 1.0f);
	void clear_sphere(int p_owner);
	void submit_impulse(Vector3 p_world_pos, float p_radius, float p_strength);
	// An impulse wave in metres and seconds (a landslide, an avalanche, calving or rockfall entering the water): one
	// crest and trough p_height high (crest to trough) and p_period long, its crest p_width wide, setting off from
	// p_world_pos along p_direction (xz). Its length is the period times the long-wave speed sqrt(g h) at the depth
	// there, as the ripple solver carries it; at most 0.78 of that depth high (the breaking limit). False where
	// there is no water or the point is off the simulated grid.
	bool submit_wave(Vector3 p_world_pos, Vector3 p_direction, float p_height, float p_period, float p_width);

private:
	WaterSolver solver;
	StepMode step_mode = STEP_MODE_PER_FRAME; // one GPU step per drawn frame (docs/ideas/optimisation.md)
	float ripple_rest_threshold = 0.0f;
	bool water_time_dirty = false; // per-frame mode: water_time advanced since the material last got it
	// NOT cached from immediately after configure() -- configure() dispatches
	// asynchronously (a render-thread post, see water_solver.h), so
	// solver.is_available() only flips true a frame or two later. _update()
	// re-checks it fresh every tick instead of trusting a stale snapshot.
	bool warned_no_device = false;

	Vector2 domain_size = Vector2(20, 20);
	int grid_resolution = 96;
	float depth = 3.0f;
	float water_level = 0.0f;
	bool tide_enabled = false;
	// NOAA CO-OPS 8443970 Boston, harcon (m, phase_GMT deg): M2, S2, N2, K1, O1.
	float tide_amplitudes[TIDE_CONSTITUENTS] = { 1.371f, 0.208f, 0.305f, 0.143f, 0.116f };
	float tide_phases[TIDE_CONSTITUENTS] = { 109.2f, 146.2f, 76.7f, 205.6f, 187.1f };
	float tide_applied = 0.0f; // the tide the surface, depths and solver stand at now (m)
	PackedFloat32Array cell_depth_mean; // cell_depth at the mean level (the tide adds to it)
	// The surface's mean level with the tide on it (relative to the node).
	float _level() const { return water_level + tide_applied; }
	// The node's world height for queries from any thread (the water contracts are read from workers: ground,
	// vegetation and rockfall jobs): read live on the main thread, else the value the main thread last saw.
	mutable std::atomic<float> origin_y_cache{ 0.0f };
	float _origin_y() const;
	void _tide_capture_mean();
	void _update_tide();
	void _apply_tide(float p_tide);
	float damping = 0.08f; // see WaterSolver::Settings::damping's own note on this value
	float ripple_amplitude = 1.0f;

	int ocean_grid_resolution = 64;
	Vector2 ocean_domain_size = Vector2(40, 40);
	int _resolved_ocean_grid_resolution() const;
	float wind_speed = 8.0f;
	Vector2 wind_direction = Vector2(1, 0);
	float wave_amplitude = 1.0f;
	int wave_cascades = 1;
	bool detail_waves = true;
	float wave_cascade_ratio = 6.0f;
	bool wave_tile_breakup = true;
	bool shore_waves = true;
	float shore_wave_curl = 1.0f;
	float shore_wave_groups = 1.0f;
	Vector2 shore_wave_direction; // (0, 0) = wind_direction
	static constexpr int SHORE_TRAINS = 2;
	static constexpr float BREAKER_INDEX = 0.78f; // H / h at breaking (McCowan)
	// Per ripple cell, per train: phase (rad), height (m), phase gradient (k times
	// the travel direction, rad/m); and each train's angular frequency.
	Vector<float> shore_phase[SHORE_TRAINS];
	Vector<float> shore_height[SHORE_TRAINS];
	Vector<float> shore_grad_x[SHORE_TRAINS];
	Vector<float> shore_grad_z[SHORE_TRAINS];
	float shore_omega[SHORE_TRAINS] = {};
	Ref<ImageTexture> shore_wave_tex_a;
	Ref<ImageTexture> shore_wave_cells; // tex_a as baked, where the shader's own is smoothed
	Ref<ImageTexture> shore_wave_tex_b;
	// Per ripple cell: how far each train is through breaking (its unbroken
	// shoaled height over the breaker height 0.78 h: 1 at the break point,
	// rising through the surf zone) and the surf similarity (Iribarren)
	// number from the local beach slope, which sets plunging or spilling.
	Vector<float> shore_stage[SHORE_TRAINS];
	Vector<float> shore_iribarren;
	// _bake_shore_waves() runs: the breakers' per-train list of nodes that can break (_update_breakers()) is kept
	// until the next bake or a change of the wave groups.
	uint32_t shore_bake_serial = 0;
	uint32_t breaker_candidates_serial = UINT32_MAX;
	float breaker_candidates_groups = -1.0f;
	int breaker_candidates_n = 0;
	LocalVector<int> breaker_candidates[2];
	// _update_breakers()'s working arrays, kept between ticks: refilled each tick, never freed and allocated again
	// (the mesh arrays are over 128 KB, so each tick's free went back to the system and paged back in).
	struct BreakerScratch {
		LocalVector<float> level;
		LocalVector<uint8_t> active;
		LocalVector<uint8_t> known;
		LocalVector<uint8_t> filled;
		LocalVector<float> node_height;
		LocalVector<float> node_stage;
		LocalVector<float> node_xi;
		LocalVector<int> cells;
		LocalVector<uint8_t> cell_listed;
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedFloat32Array tangents;
		PackedColorArray colors;
		PackedVector2Array uvs;
		PackedInt32Array indices;
	} breaker_scratch;
	Ref<ImageTexture> shore_wave_tex_c;
	Ref<ImageTexture> still_depth_texture; // Compatibility only: see _push_still_depth()
	// Plunging lips (docs/ideas/water.md "Step 5e", after Thurey et al. 2007):
	// a closed sheet swept along each breaking crest, rebuilt every tick from
	// the shore waves' phase field, drawn with the water material (its vertex
	// colour alpha 0 marks it), plus the spray it throws.
	MeshInstance3D *breaker_instance = nullptr;
	Ref<ArrayMesh> breaker_mesh;
	GPUParticles3D *breaker_spray = nullptr;
	Ref<ParticleProcessMaterial> breaker_spray_material;
	Ref<ImageTexture> breaker_spray_points_tex;
	Ref<ImageTexture> breaker_spray_dirs_tex;
	bool shore_spray = true;
	int shore_spray_amount = 3000;
	int breaker_stat_points = 0;
	int breaker_stat_vertices = 0;
	int breaker_stat_triangles = 0;
	float breaker_stat_spray_rate = 0.0f;
	float breaker_stat_ms = 0.0f;
	RandomPCG breaker_rng;
	// The passes drawn for the first time during play (the underwater ones, the breakers' lips) are held back until
	// their shaders are compiled.
	struct FirstUse {
		Ref<ShaderReplacement> replacement;
		uint32_t features = 0;
		String defines;
		String source; // without the defines
	};
	bool _first_use_waits() const;
	bool _first_use_fits(const FirstUse &p_use) const;
	void _first_use_start(FirstUse &r_use);
	String _drawn_src() const;
	Ref<ShaderMaterial> breaker_material;
	LocalVector<StringName> breaker_params; // uniforms the lips copy from water_material
	void _copy_breaker_params();
	FirstUse breaker_first_use;
	bool _breaker_ready();
	void _breaker_prepared();
	void _make_breaker_material(const Ref<Shader> &p_shader);
	Ref<Material> _breaker_material();
	void _update_breakers();
	// The lips' build on its own thread (physics/physx_3d/water/breakers_thread, read every frame): see _update_breakers().
	struct BreakerJob {
		// In (main thread, _breakers_kick()).
		float time = 0.0f;
		Transform3D to_local;
		float origin_y = 0.0f;
		Vector3 eye; // the camera
		float winding = 1.0f;
		bool enabled = false;
		bool pending = false; // a compute not yet applied
		bool gpu = false; // breakers_gpu: ring records instead of a mesh
		int slot_capacity = 0; // the GPU mesh's ring slots at the kick
		float spacing = 0.2f; // crest spacing along the lip (m)
		// Out (_breakers_compute()).
		bool hide = false;
		bool has_mesh = false;
		RenderingServerTypes::SurfaceData surface;
		LocalVector<Vector3> spray_points;
		LocalVector<Vector3> spray_dirs;
		LocalVector<float> spray_weights;
		float spray_rate = 0.0f;
		float spray_speed = 0.0f;
		int points = 0;
		int vertices = 0;
		int triangles = 0;
		float compute_ms = 0.0f;
		int slots = 0; // breakers_gpu: ring slots this tick's pieces take
		float nearest = INFINITY; // m from the eye to the nearest ring
		AABB box; // round all the rings and what they throw (local)
		Vector<float> rings; // breakers_gpu: 16 floats a slot (see the lip shader's lip_rings_tex)
	} breaker_job;
	// The lips shaped on the GPU (physics/physx_3d/water/breakers_gpu, read every frame; docs/ideas/water.md "The
	// plunging lips' CPU cost", step 2): the CPU writes one record per ring, the lip shader builds the ring.
	bool breaker_gpu_on = false;
	float breaker_nearest = INFINITY; // BreakerJob::nearest of the lips drawn, and the eye it was measured from
	Vector3 breaker_nearest_from;
	bool breaker_gpu_root = false; // physics/physx_3d/water/breakers_gpu_root: ring roots on the GPU's surface height
	int breaker_gpu_samples = 8; // physics/physx_3d/water/breakers_gpu_samples: cross-section samples (the CPU's 8)
	int breaker_gpu_capacity = 0; // ring slots of the GPU mesh (0: the CPU's mesh)
	int breaker_gpu_mesh_samples = 0;
	bool breaker_gpu_splash = false; // physics/physx_3d/water/breakers_gpu_splash: the splash-up after the jet lands
	bool breaker_gpu_mesh_splash = false;
	float breaker_spacing = 0.2f; // physics/physx_3d/water/breakers_crest_spacing
	Ref<ImageTexture> breaker_rings_tex;
	void _breakers_apply_gpu(bool p_visible);
	void _breakers_read_settings();
	String _breaker_defines() const;
	bool breaker_thread_on = true;
	bool breaker_busy = false;
	Thread breaker_thread;
	Semaphore breaker_go;
	Semaphore breaker_done;
	SafeFlag breaker_thread_quit;
	void _breakers_kick();
	void _breakers_compute();
	void _breakers_join();
	void _breakers_apply();
	void _breakers_stop_thread();
	static void _breakers_thread_main(void *p_self);
	float _sample_height_at(Vector3 p_world_pos, ObjectID p_wake, float p_origin_y) const;
	// The node's own reads, which don't keep the water awake (see _why_awake()).
	float _own_height(const Vector3 &p_world_pos) const { return _sample_height_at(p_world_pos, ObjectID(), _origin_y()); }
	float _own_vertical_speed(const Vector3 &p_world_pos) const;
	Vector3 _own_flow(const Vector3 &p_world_pos) const;
	void _hide_breakers();
	void _update_breaker_spray(const LocalVector<Vector3> &p_points, const LocalVector<Vector3> &p_dirs, const LocalVector<float> &p_weights, float p_rate, float p_speed);
	static Ref<Mesh> _spray_droplet_mesh();
	// Wave impact spray (docs/ideas/water.md "Wave impact spray on rocks and cliffs"): where an arriving crest meets a
	// steep face from the rock contact map, breaking or nearly so, the up-rush is thrown up the face as a jet that breaks
	// into drops and a white cloud (Peregrine 2003). impact_spray_amount: droplets alive at most.
	bool impact_spray = true;
	int impact_spray_amount = 8000;
	float impact_spray_rate = 0.0f;
	uint32_t impact_spray_tick = 0;
	// Waves meeting cliffs and stacks (docs/ideas/water.md "Waves reflected off cliffs, sheltered behind stacks"): the
	// last whole contact map (the CPU twin of contact_foam_tex).
	float wave_reflection = 0.8f;
	bool wave_shelter = true;
	Vector<uint8_t> obstacle_pixels;
	int obstacle_res = 0;
	Vector2 obstacle_center;
	float obstacle_extent = 0.0f;
	Vector2 _wave_travel(float *r_lambda) const;
	bool _obstacle_texel(float p_wx, float p_wz, Color &r_c) const;
	float _obstacle_lee_at(float p_wx, float p_wz) const;
	float _obstacle_reflect_at(float p_wx, float p_wz, Vector2 &r_mirror) const;
	RandomPCG impact_rng;
	GPUParticles3D *impact_spray_node = nullptr;
	Ref<ParticleProcessMaterial> impact_spray_material;
	GPUParticles3D *impact_cloud_node = nullptr;
	Ref<ParticleProcessMaterial> impact_cloud_material;
	Ref<ImageTexture> impact_points_tex;
	Ref<ImageTexture> impact_normals_tex;
	void _update_impact_spray();
	void _impact_spray_off();
	bool crest_spray = true;
	int crest_spray_amount = 6000;
	float crest_spray_rate = 0.0f;
	uint32_t crest_spray_tick = 0;
	GPUParticles3D *crest_spray_node = nullptr;
	Ref<ParticleProcessMaterial> crest_spray_material;
	Ref<ImageTexture> crest_spray_points_tex;
	GPUParticles3D *crest_spume_node = nullptr;
	Ref<ParticleProcessMaterial> crest_spume_material;
	void _make_crest_spume();
	RandomPCG crest_rng;
	void _update_crest_spray();
	struct CrestSheet {
		Vector3 root; // where the sheet leaves the crest (world)
		Vector3 across; // along the crest (unit, horizontal)
		Vector3 throw_dir; // horizontal launch direction (unit)
		float speed = 0.0f; // horizontal launch speed (m/s)
		float rise = 0.0f; // vertical launch speed (m/s)
		float span = 1.0f; // metres along the crest at launch
		float feed = 0.3f; // seconds the root keeps feeding the sheet
		float life = 1.0f; // seconds
		float age = 0.0f;
		float seed = 0.0f;
	};
	bool crest_sheets = true;
	int crest_sheet_amount = 40;
	LocalVector<CrestSheet> sheets;
	MeshInstance3D *sheet_instance = nullptr;
	Ref<ArrayMesh> sheet_mesh;
	Ref<ShaderMaterial> sheet_material;
	RandomPCG sheet_rng;
	float sheet_fold_share = 0.0f;
	float sheet_spawn = 0.0f;
	void _update_crest_sheets(float p_dt);
	void _update_foam_streaks();
	// The summed cascades' Jacobian (Tessendorf's folding test, as the shader's foam) at the resting point
	// (p_x, p_z) relative to the grid centre, and the surface point it moves to (relative to the node).
	float _ocean_jacobian_at(float p_x, float p_z, float p_fade, Vector3 &r_point) const;
	void _bake_shore_waves();
	Vector<float> _shore_crest_near(float p_reach) const;
	void _update_shore_material();
	// The shore waves' height at (p_x, p_z) relative to the grid centre, and its rate of change.
	float _shore_eta_at(float p_x, float p_z, float *r_rate = nullptr) const;
	float _shore_wave_set(float p_theta, int p_train) const;
	// Cascades 1.. (cascade 0 is the main solver's own ocean): an ocean-only
	// WaterSolver each (a tiny resting ripple grid), its textures and readbacks.
	struct WaveCascade {
		WaterSolver solver;
		Vector2 domain;
		Ref<Texture2DRD> height_tex;
		Ref<Texture2DRD> disp_tex;
		Ref<Texture2DRD> deriv_tex;
		Ref<Texture2DRD> foam_tex;
		WaterOceanGrid grid;
		WaterOceanGrid previous;
		int n = 0;
		Vector2 cached_domain;
		double time = 0.0;
		double previous_time = 0.0;
	};
	LocalVector<WaveCascade *> extra_cascades;
	WaveCascade *detail_cascade = nullptr; // the detail waves' tile (the normal; displaced near the camera on the open sea mesh), or null
	int detail_resolution = 128;
	float _detail_k_min() const; // the finest cascade's Nyquist wavenumber (rad/m)
	float _wind_sea_sigma(float p_k_lo, float p_k_hi) const;
	float _shore_height() const;
	float _shore_wind_sea_height() const;
	float _shore_period() const;
	float measured_sigma = -1.0f; // the simulated sea's rms height (m), from the CPU grids; < 0 until read
	int sigma_countdown = 0;
	bool surface_top_stale = true; // a readback landed since _measure_surface_top()
	bool surface_top_known = false;
	float surface_top_waves = 0.0f; // m over the still level, without a cliff's reflection
	float surface_top_ripples = 0.0f; // the ripple grid's highest, level included
	void _measure_surface_top();
	void _update_surface_top();
	float shore_baked_height = -1.0f; // the swell height the shore waves were last baked for (m)
	float shore_crest = 0.0f; // the highest a shore wave can stand over the still water (m)
	float shore_baked_period = 8.0f; // and their period (s)
	void _configure_cascades(const WaterSolver::Settings &p_base);
	void _clear_cascades();
	// The wavenumber where cascade i hands over to cascade i + 1 (rad/m).
	float _cascade_split(int p_index) const;
	float cull_margin = 0.0f;
	float fetch = 0.0f;
	WaveSpreading wave_spreading = WAVE_SPREADING_DONELAN_BANNER;
	float swell = 0.0f;
	// A moderate North Atlantic swell (Hs 1-2 m at 10-12 s is the common case: Young 1999, Semedo et al. 2011),
	// crossing the default wind at about 37 degrees.
	float swell_height = 1.2f;
	float swell_period = 11.0f;
	Vector2 swell_direction = Vector2(0.8f, 0.6f);
	Vector4 _remote_swell() const;
	void _apply_remote_swell();
	float render_extent = 0.0f;
	int mesh_detail = 1;
	float near_mesh_step = 0.0f;
	static constexpr float NEAR_MESH_GROWTH = 0.08f;
	bool follow_weather = true;
	bool wind_explicit = false; // set_wind_speed/direction called by hand: the weather does not drive the sea
	bool weather_sea_valid = false;
	uint64_t weather_snap_serial = 0;
	double weather_advanced_seen = 0.0;
	double weather_check_accum = 0.0;
	float weather_sea_speed = 8.0f;
	Vector2 weather_sea_direction = Vector2(1, 0);
	void _follow_weather(double p_delta);
	double water_time = 0.0; // shader clock (water_time), advanced only in a running game
	float choppiness = 1.0f;
	NormalMode normal_mode = NORMAL_MODE_PER_PIXEL;
	bool foam_enabled = true;
	float foam_threshold = 0.7f;
	bool whitecap_auto = true;
	float whitecap_cover_scale = 1.0f;
	float whitecap_threshold = 0.7f; // steered threshold
	float whitecap_pushed = -100.0f; // last one sent to the solvers and material
	float whitecap_measured = -1.0f;
	double whitecap_clock = -1.0;
	float whitecap_fit_wind = -1.0f; // the wind the threshold's feedforward last followed
	double whitecap_fill_start = 0.0; // when the persistent foam last started filling (a start or a big change)
	float _live_foam_threshold() const { return whitecap_auto ? whitecap_threshold : foam_threshold; }
	void _steer_whitecaps();
	void _push_foam_settings();
	float foam_persistence = 2.5f;
	float shore_foam_band = 0.5f;
	bool contact_foam = true;
	uint32_t contact_foam_mask = 0xFFFFFFFF;
	float contact_foam_width = 1.2f;
	float contact_foam_strength = 0.9f;
	float contact_foam_depth = 0.6f;
	float contact_foam_extent = 96.0f;
	WaterContactMap contact_map;
	Ref<ImageTexture> contact_texture;
	bool contact_shown = false;
	bool contact_away = false; // the surface lies outside the map's square: nothing measured
	Vector2 contact_away_at = Vector2(1e30f, 1e30f); // where the square lay then
	bool contact_spread = false; // was away once: the first map comes over a few ticks
	bool _drawn_within(const Vector2 &p_center, float p_half) const;
	bool contact_dirty = true; // measure again at the next tick
	int contact_settle_ticks = 30; // one more measure this many physics ticks after the start (bodies built late)
	void _update_contact_foam();
	void _push_contact_foam();
	void _push_shore_wave_activity();
	float shore_wave_activity_sent = -1.0f;
	// Open water past the simulated square (render_extent > domain, no surface_mesh): true = it is open, deep sea
	// everywhere past the square (full chop, wet, never lifted onto the ground) -- for a sea whose ripple square
	// follows a focus that may sit over land; false = the square's edge seabed carries on outward (a beach scene).
	bool open_sea_beyond = false;
	float shore_undertow = 0.3f;
	float swash_run_up = 0.3f;
	float swash_drain_speed = 0.12f;
	float wet_sand_dry_time = 12.0f;
	bool contact_wetness = true;
	uint64_t contact_wet_serial = 0;
	Vector<float> contact_wet_cells;
	void _wet_ground();
	// Longest side of the surface_mesh footprint (0 = none), for auto fetch.
	real_t footprint_extent = 0.0;

	MeshInstance3D *mesh_instance = nullptr;
	Ref<Mesh> surface_mesh;
	Ref<Mesh> water_mesh; // what mesh_instance draws: a PlaneMesh, or the resampled surface_mesh footprint

	// World XZ the simulation grids are centered on (node origin, plus the
	// footprint's center when surface_mesh is set), and the ripple domain
	// actually in use -- both fixed at _rebuild().
	Vector2 grid_center;
	// The wind sea's sigma over k in [0.001, 100] (_wind_sea_sigma, a 256-step spectral sum), kept for its inputs
	// (wind, amplitude, fetch): the breaking and shore-height contracts read it per query, from any thread.
	mutable Vector3 breaking_sigma_key = Vector3(-1, -1, -1);
	mutable float breaking_sigma = 0.0f;
	mutable SpinLock breaking_sigma_lock;
	float _wind_sea_sigma_full() const;
	Vector2 active_domain_size;
	// Wet/dry cells from the surface_mesh footprint (empty = none set), and
	// the still-water depth per ripple cell actually in use (<= 0 = dry;
	// empty = the constant depth everywhere). CPU copies for is_wet() and
	// sample_height().
	PackedByteArray footprint_mask;
	PackedFloat32Array cell_depth;
	// Suspended load (WorldWater sediment), the body well mixed (a lake or pool; the open sea dilutes it to nothing),
	// and the source rate the contract hands in, held until the caller's next call.
	Vector2 sediment;
	Vector2 sediment_src;
	uint64_t sediment_src_frame = 0;
	float sediment_src_age = 1e9f;
	Vector2 sediment_shown = Vector2(-1.0f, -1.0f);
	void _sediment_update(double p_delta);
	// WaterSolver::shallow_fade() of each cell_depth, for sample_height()'s
	// ocean fade (bilinear on this, so a wall cell doesn't drag it down).
	PackedFloat32Array cell_fade;
	void _update_cell_fade();
	bool seabed_from_floor = false;
	uint32_t seabed_collision_mask = 1;
	real_t seabed_probe_height = 100.0;
	float shallow_fade_depth = 1.0f;
	// Seabed rays need the floor in the physics space, so with
	// seabed_from_floor the solver is configured on the first physics tick.
	bool seabed_pending = false;
	int seabed_tries = 0;
	bool seabed_remeasure_pending = false;
	NodePath terrain_source;
	ObjectID terrain_connected;
	void _connect_terrain();
	void _disconnect_terrain();
	void _on_terrain_holes_changed(const Rect2 &p_rect);
	float _rest_depth_at(float p_rel_x, float p_rel_z) const; // the measured seabed's still-water depth (m)
	// The ground under the water at the terrain's own detail (shore_ground, heights relative to this node), where the
	// terrain can sample itself on a grid: the waterline follows it instead of the solver's coarse cells.
	PackedFloat32Array shore_ground;
	Vector2i shore_ground_size;
	Vector2 shore_ground_min;
	float shore_ground_spacing = 0.0f;
	Ref<ImageTexture> shore_ground_texture;
	void _bake_shore_ground();
	bool _shore_ground_at(float p_world_x, float p_world_z, float &r_ground) const;
	float _storm_runup(float p_slope, bool &r_lately) const;
	mutable SafeFlag swash_queried; // sample_swash() was called: keep the swash readback on // remeasure_seabed(): rays on the next tick, then in place
	Ref<ShaderMaterial> water_material;
	int water_type = 0; // WaterTypes::Type
	// The features compiled into the water shader (water_variant_defines() in the .cpp): one bit per WF_ group.
	enum ShaderFeature : uint32_t {
		SHADER_FEATURE_SHORE_WAVES = 1,
		SHADER_FEATURE_DETAIL = 2,
		SHADER_FEATURE_CONTACT_FOAM = 4,
		SHADER_FEATURE_FLOW = 8,
		SHADER_FEATURE_SHORE_GROUND = 16,
		SHADER_FEATURE_VERTEX_NORMALS = 32, // the normal and foam per vertex
	};
	// Kept beside them in the world cache: the camera went under this water, so the next run compiles for it at load.
	static constexpr uint32_t SEEN_UNDERWATER = 1 << 16;
	bool seen_underwater = false;
	uint32_t shader_features = 0;
	int features_settling = 0; // frames the surface still waits, undrawn, for its first step to settle its features
	String features_cache_name; // this surface's piece of the world cache holding the features its last run ended with
	void _seed_shader_features();
	void _store_shader_features();
	int64_t features_store_task = -1; // writes the file on a worker thread
	String _water_src() const { return _water_src(shader_features); }
	String _water_src(uint32_t p_features) const;
	// Whether water_material still draws with this node's own shader. Asked every frame: the sources (hundreds of
	// kilobytes) are put together and compared again only when the material's code or the variant changed.
	bool _water_shader_is_own() const;
	mutable String own_shader_code; // the code last compared, held so its address stays its own
	mutable uint32_t own_shader_features = 0;
	mutable bool own_shader = false;
	void _set_shader_feature(uint32_t p_feature, bool p_on);
	// A feature that joins while the surface is drawn waits for its variant to compile on the workers, with the old
	// variant on screen (ShaderReplacement).
	struct VariantMaterial {
		Ref<ShaderMaterial> material;
		String defines;
	};
	void _variant_materials(LocalVector<VariantMaterial> &r_materials) const;
	Ref<ShaderReplacement> variant_replacement;
	LocalVector<String> variant_replacement_defines; // of the materials it was started for, in order
	bool _variant_same(const LocalVector<VariantMaterial> &p_materials, const LocalVector<String> &p_defines) const;
	void _variant_set(const LocalVector<VariantMaterial> &p_materials, const Ref<ShaderReplacement> &p_prepared, uint32_t p_from);
	uint32_t shader_features_pending = 0;
	void _prepare_variant();
	void _variant_ready();
	// Phones: the settled uniforms as constants (physics/physx_3d/water/settled_uniforms). settled_shader draws from the first
	// frame on; general_shader, the source it is made from, is compiled only if the uniforms keep changing.
	WaterSettledShader settled;
	Ref<Shader> settled_shader;
	Ref<Shader> general_shader;
	Ref<Shader> variant_general; // the general shader of the variant being made
	Ref<ShaderReplacement> settled_replacement;
	LocalVector<String> settled_replacement_defines;
	bool settled_replacement_general = false; // it makes the general shader
	void _settled_replace(const Ref<Shader> &p_general, const Callable &p_ready);
	bool settled_first = false; // the surface waits, undrawn, for its first settled shader
	bool settled_draft = false; // made while some uniforms may still change: a last one follows
	bool settled_dirty = false; // a constant changed: a shader without it is due
	double settled_wait = 0.0; // seconds still to watch before the next one is made
	int settled_wait_frames = 0;
	bool lab_old_mirror = false; // Phone lab only.
	bool _lab_wants_old_mirror() const;
	int settled_returns = 0; // how often a constant changed after all
	static constexpr int MAX_SETTLED_RETURNS = 8; // then the scene keeps changing its water: the general shader stays
	void _update_settled(double p_delta);
	bool _settled_wanted() const;
	void _settled_weather();
	void _settled_read(const Ref<Shader> &p_general);
	void _settled_leave_possible();
	void _settled_start(bool p_draft);
	void _settled_ready();
	void _settled_draw(const Ref<Shader> &p_shader);
	void _settled_general_ready();
	void _show_surface();
	void _settled_undo();
	void _first_use_add(FirstUse &r_use, const String &p_defines, const Ref<Mesh> &p_mesh, bool p_traced) const;
	Vector2 current;
	float flow_period = 2.0f;
	// Solved flow per ripple cell (x, z m/s), empty = the uniform current.
	PackedVector2Array flow_cells;
	bool live_flow = true;
	float wall_friction = 1.5f;
	float flow_foam = 1.0f;
	float flow_foam_persistence = 8.0f;
	bool flow_foam_impact = true;
	bool live_advected_ripples = true;
	PackedFloat32Array flow_faces; // baked face fluxes sent to the solver (4 a cell), empty = none
	Vector<float> cached_live_velocity; // live face velocities read back (2 a cell)
	Ref<Texture2DRD> live_flow_texture;
	Ref<Texture2DRD> live_offset_texture; // advected ripple coordinates (water_flow_offset.glsl)
	void _send_flow_to_solver();
	Vector2 _live_flow_at(float p_x, float p_z) const;
	Ref<Image> flow_image;
	Ref<ImageTexture> flow_texture;
	void _bake_flow();
	void _update_flow_material();
	void _update_detail_material();
	// Flow at grid-relative (x, z), as the shader's flow_at().
	Vector2 _flow_at(float p_x, float p_z) const;
	// Rivers flowing in (PhysXRiver3D's mouth): each spreads as a turbulent
	// jet, a plume added to the flow over the simulated square.
	struct Inflow {
		int64_t owner = 0;
		Vector3 at; // world, the shoreline
		Vector3 direction; // world, horizontal unit
		float width = 1.0f;
		float discharge = 0.0f;
	};
	LocalVector<Inflow> inflows;
	// Rivers leaving (PhysXRiver3D's source_lake): each drains over its sill; the water converges on it.
	struct Outflow {
		int64_t owner = 0;
		Vector3 at; // world, the sill's centre
		Vector3 direction; // world, horizontal unit, out of the lake
		float width = 1.0f;
		float crest = 0.0f; // world height of the sill
		float coefficient = 0.85f;
	};
	LocalVector<Outflow> outflows;
	bool level_from_flows = false; // the level settles where the outlets pass the inflows (docs "Lake outlets")
	float catchment_inflow = 0.0f; // m^3/s from rain and springs, besides the rivers flowing in
	// Storm runoff (docs/ideas/rain.md, step 3): the world's runoff (WeatherRunoff3D) reaching the lake other than by
	// the rivers flowing in (their own storm flow comes with their inflows), read every 10 s.
	float rain_inflow = 0.0f;
	double rain_check = 0.0;
	void _rain_inflow_update(double p_delta);
	// High-water marks (WorldWater.high_water_at, docs/ideas/water.md "High-water marks"): a lake whose level the
	// outlets set keeps the level of its median annual flood (flood_peak_ratio times its base inflow, on
	// flood_peak_day) and the highest storm level of the last year; flood_clock counts the weather's days.
	float flood_peak_ratio = 6.0f;
	int flood_peak_day = 110;
	double flood_clock = 0.0;
	float flood_season = -Math::INF; // world y
	float flood_base = Math::INF; // world y, the level its rivers' base flow keeps, no rain
	float flood_storm = -Math::INF; // world y
	double flood_storm_t = 0.0;
	// The sea's strandline (no outlets, shore_waves on): the 2% wave run-up (Stockdon et al. 2006) of the year's storm
	// waves (storm_wave_ratio times the swell's rms height, on storm_day) or of higher waves seen in the last year.
	float storm_wave_ratio = 4.0f;
	int storm_day = 15;
	float sea_storm_h = 0.0f; // m, the highest offshore wave height seen
	float sea_wave_h = -1.0f; // m, the offshore wave height now (wind and fetch capped), read every 10 s
	// How far a place lies from enclosed water's outline (m, 0 on the water), per ripple cell of its square: a flood's
	// mark holds only where the water could get to from there. Empty on open water. Vegetation's threads read it.
	struct ShoreReach {
		PackedFloat32Array away;
		Vector2 lo; // world xz of the square's low corner
		Vector2 cell;
		int n = 0;
	};
	ShoreReach shore_reach;
	mutable SpinLock shore_reach_lock;
	void _build_shore_reach();
	static constexpr float MAX_SHORE = 100.0f; // m past the outline a flood or a storm's swash is looked for
	float _outline_distance(const Vector3 &p_world_pos) const;
	bool _off_its_shore(const Vector3 &p_world_pos, float p_away) const;
	double sea_storm_t = 0.0;
	double sea_check = 0.0;
	float _level_for_inflow(float p_q_in) const; // world y where the outlets pass p_q_in
	void _flood_marks_update();
	void _settle_level();
	PackedVector2Array plume_cells; // m/s per ripple cell, world xz
	Ref<ImageTexture> plume_texture;
	void _bake_plumes();
	Vector2 _plume_at(float p_x, float p_z) const;
	// The shader's flow_phases() at grid-relative (x, z): the two phases' offsets and the first's weight.
	float _flow_phases(float p_x, float p_z, Vector2 &r_offset_a, Vector2 &r_offset_b) const;
	// An ocean grid (one of WaterOceanGrid's arrays) at grid-relative (x, z), carried by the flow (the shader's ocean_tex()).
	float _tile_blend_sample(const float *p_grid, int p_n, Vector2 p_domain, float p_world_x, float p_world_z) const;
	float _ocean_flow_sample(const float *p_grid, float p_x, float p_z, float p_weight, const Vector2 &p_offset_a, const Vector2 &p_offset_b, int p_n, Vector2 p_domain) const;
	// Two grids of one layer (the displacements) read at the same point: the same values as two calls, the lattice,
	// offsets and cell lookups worked out once.
	Vector2 _tile_blend_sample2(const float *p_a, const float *p_b, int p_n, Vector2 p_domain, float p_world_x, float p_world_z) const;
	Vector2 _ocean_flow_sample2(const float *p_a, const float *p_b, float p_x, float p_z, float p_weight, const Vector2 &p_offset_a, const Vector2 &p_offset_b, int p_n, Vector2 p_domain) const;
	ObjectID wakes[MAX_WAKES];
	Vector2 mesh_offset; // see _update_mesh_offset()
	void _update_mesh_offset();
	void _update_cull_box();
	float _wave_room() const;
	Ref<Texture2DRD> ripple_height_tex;
	Ref<Texture2DRD> ocean_height_tex;
	Ref<Texture2DRD> ocean_fade_tex;
	Ref<Texture2DRD> shore_depth_tex;
	Ref<Texture2DRD> ocean_disp_tex;
	Ref<Texture2DRD> ocean_deriv_tex;
	Ref<Texture2DRD> ocean_foam_tex;
	Ref<Texture2DRD> shore_foam_tex;
	Ref<Texture2DRD> swash_tex;
	Ref<Texture2DRD> caustics_texture;
	mutable bool caustics_texture_shared = false; // get_caustics_texture() handed it out
	mutable bool flow_texture_shared = false; // get_live_flow_texture() did
	bool textures_bound = false; // set once, after the solver's RD textures actually exist (see _update())
	// Unhooks every Texture2DRD above from the solver's RD textures, before
	// they're freed: the materials holding them (the water's, and caustics
	// receivers -- often scene sub-resources, so the same objects outlive
	// this node across a scene reload) fall back to their defaults instead
	// of drawing with freed textures.
	void _detach_textures();

	bool underwater_enabled = true;
	float underwater_meniscus = 0.35f;
	bool underwater_caustic_shafts = false;
	bool underwater_shown = false;
	Vector3 water_light_sun_dir = Vector3(0, -1, 0);
	Vector3 water_light_sun_irradiance;
	Vector3 water_light_sun_travel; // the scene sun's direction of travel while it is up, else zero
	Vector3 water_light_sky;
	bool underwater_camera_below = false;
	MeshInstance3D *underwater_fog_instance = nullptr;
	Ref<ShaderMaterial> underwater_fog_material;
	Ref<ShaderMaterial> underwater_surface_material;
	Ref<Mesh> underwater_quad;
	FirstUse underwater_first_use;
	bool _underwater_ready();
	void _underwater_prepared();
	void _make_underwater_materials(const Ref<Shader> &p_fog, const Ref<Shader> &p_surface);
	LocalVector<StringName> underwater_shared_params; // uniforms the passes copy from water_material
	void _copy_underwater_params();
	// Lamps under the water (docs/ideas/water.md "Lamp beams under water"): the nearest omni and spot lights
	// below the surface, found every half second while the camera is under, scattered into beams.
	LocalVector<ObjectID> underwater_lamps;
	int underwater_lamp_scan = 0;
	void _scan_underwater_lamps(const Vector3 &p_camera, float p_level);
	void _update_underwater_lamps();
	RID underwater_sky_baked;
	int underwater_sky_rebake = 0;
	int underwater_sky_black_reads = 0; // readbacks in a row with a black sky (3: a dark sky, not an undrawn one)
	Color underwater_sky_radiance;
	bool underwater_sky_read = false; // a readback (lit, or dark three times) was taken
	Ref<WaterSkyReadback> underwater_sky_readback;
	void _update_water_light(const Camera3D *p_camera);
	void _update_underwater();
	void _set_underwater_shown(bool p_shown);
	// Raster reflections from above (sky panorama + sun glitter), see water_raster_reflections.h.
	bool raster_reflections = true;
	WaterRasterReflections raster_reflection_state;
	bool _per_pixel_normals_shown() const;
	void _update_raster_reflections();
	// Water clip capsules from the "water_clippers" group (each has get_water_clip_capsules()), polled.
	double water_clip_poll = 0.0;
	PackedFloat32Array water_clip_last;
	Vector2 water_clip_eye; // where the camera was when they were last picked
	Ref<ImageTexture> water_clip_texture; // 32 x 2 RGBA float: the capsules (see the shader's water_clip_tex)
	void _update_water_clips(double p_delta);
	bool caustics_enabled = true; // a draw pass every frame (the desktop measures and trims it)
	Vector3 caustics_sun_direction = Vector3(-0.35f, -1.0f, -0.25f);
	float caustics_reference_depth = 2.5f;
	bool reflected_light_enabled = false;
	float reflected_light_energy = 1.0f; // 1: what the water really mirrors
	WaterLightMap reflected_light;
	void _update_reflected_light();
	float foam_shade = 0.8f; // of the sun a full foam cover stops on its way to the bed (the caustics map)

	Vector<float> cached_ripple_height;
	int cached_ripple_n = 0;
	Vector2 cached_ripple_domain;
	WaterOceanGrid cached_ocean;
	int cached_ocean_n = 0;
	Vector2 cached_ocean_domain;
	// The readback before the cached one, and when each was read: sample_vertical_speed().
	double cached_ripple_time = 0.0;
	double cached_ocean_time = 0.0;
	Vector<float> previous_ripple_height;
	WaterOceanGrid previous_ocean;
	double previous_ripple_time = 0.0;
	double previous_ocean_time = 0.0;
	float _ripple_height_at(const Vector<float> &p_height, float p_x, float p_z) const;
	float _ocean_fade_at(float p_x, float p_z) const;
	// All cascades' height at the surface point now over (p_x, p_z) (inverting the choppy displacement); with
	// p_previous, from the readbacks before the cached ones.
	float _ocean_height_at(bool p_previous, float p_x, float p_z, float p_fade) const;

	int frames_since_refresh = 0;
	// CPU cache refresh for sample_height() only -- rendering is unthrottled/automatic via the zero-copy textures.
	// Every tick: the readback lands every step anyway and the copy is a COW share, while refreshing
	// every 4th tick froze the heights in between and then jumped them several cm (rough seas), which
	// jolted buoyancy and anything resting on sampled water.
	static constexpr int REFRESH_EVERY_FRAMES = 1;

	void _rebuild();
	// Footprint triangles of surface_mesh in node-local XZ (degenerates dropped).
	Vector<Vector2> _collect_footprint() const;
	void _configure_solver();
	void _push_still_depth();
	void _reinit_spectrum();
	void _set_spreading();
	// Casts the seabed rays; fills cell_depth.
	int _sample_seabed(bool p_quiet = false);
	static PackedByteArray _rasterize_wet_mask(const Vector<Vector2> &p_tris, Vector2 p_center, Vector2 p_domain, int p_n);
	// Plane over [-extent/2, extent/2]^2: uniform cells over the simulated
	// p_inner size, then spacing growing geometrically outward.
	Ref<Mesh> _build_extended_plane(Vector2 p_inner, int p_inner_cells, real_t p_extent, real_t p_near_step) const;
	Ref<Mesh> _build_footprint_mesh(const Vector<Vector2> &p_tris, const Rect2 &p_bounds, int p_cells) const;
	void _bind_textures();
	void _refresh_cpu_cache();
	void _update(double p_delta); // one physics tick
	void _frame_update(); // per-frame mode: the frame's ticks in one step
	// Rest (_frame_update()): water that no view has seen for a while, that nobody outside has read and nothing has
	// stirred takes one full step in WaterSolver::REST_REFRESH_STEPS; the waves of a frame that does see it are worked
	// out in that frame.
	static constexpr int REST_UNSEEN_FRAMES = 30; // more than the readback's few, so turning round doesn't flip it
	static constexpr int REST_UNREAD_FRAMES = 60;
	static constexpr int REST_STEADY_FRAMES = 4; // two reads this close are one reader that goes on reading
	mutable SafeFlag read_outside; // sample_height() and its kind were called from outside
	void _note_read() const; // sets it, unless the reader only glances (WorldWaterGlance)
	int unseen_frames = 0;
	int unread_frames = 0;
	int last_read_frames = REST_UNREAD_FRAMES;
	int rest_frame = 0;
	float rest_hold = 0.0f; // seconds the ripples still need to run
	const char *awake_reason = "starting";
	const char *_why_awake(); // null: it may rest
	bool _lips_near_camera() const;
	AABB _seen_box() const;
	void _after_step();
	void _render_caustics();
	AABB _caustics_seen_box() const;
	// p_repeat: wrap around instead of clamping at the edge (the FFT ocean is
	// periodic).
	float _bilinear_sample(const Vector<float> &p_grid, int p_n, Vector2 p_domain, float p_world_x, float p_world_z, bool p_repeat = false) const;
	// The water carries on past the simulated square (render_extent), and
	// whether world XZ (relative to grid_center) is inside what's drawn.
	bool _open_beyond() const;
	bool _inside_render_extent(float p_rel_x, float p_rel_z) const;
};

VARIANT_ENUM_CAST(PhysXWaterSurface3D::NormalMode);
VARIANT_ENUM_CAST(PhysXWaterSurface3D::WaveSpreading);
VARIANT_ENUM_CAST(PhysXWaterSurface3D::StepMode);
VARIANT_ENUM_CAST(PhysXWaterSurface3D::TideConstituent);
