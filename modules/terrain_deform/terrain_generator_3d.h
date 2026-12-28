/**************************************************************************/
/*  terrain_generator_3d.h                                                */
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

#include "terrain_dmath.h"
#include "terrain_sky.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"

#include "core/templates/hash_set.h"
#include "core/templates/safe_refcount.h"
#include "climate_recipe.h"

#include "core/templates/local_vector.h"

#include <memory>
#include "core/variant/typed_array.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/mesh.h"

#include "modules/noise/noise.h"

struct WorldResurgence;

// Generates mountain ranges for a whole world: uplift (where the rock rises: a painted map, Path3D ranges, noise)
// against fluvial erosion by the stream power law, run to equilibrium on a coarse grid (Cordonnier et al. 2016,
// Braun and Willett 2013 solver; see terrain_stream_power.h and docs/ideas/terrain-generation.md). The result is
// sampled bicubically onto Terrain3D (by name) or a HeightMapShape3D; a TerrainDeformer3D's brushes (rivers,
// roads, plots) are lifted before the write and re-applied on the new ground.
class TerrainGenerator3D : public Node3D {
	GDCLASS(TerrainGenerator3D, Node3D);

public:
	enum OutletEdge {
		OUTLET_NEGATIVE_X = 1,
		OUTLET_POSITIVE_X = 2,
		OUTLET_NEGATIVE_Z = 4,
		OUTLET_POSITIVE_Z = 8,
	};
	enum SandSeaKind {
		SAND_SEA_TRANSVERSE, // one wind: ridges across it
		SAND_SEA_BARCHAN, // one wind over thin sand: crescents
		SAND_SEA_LINEAR, // two winds 120 degrees apart: ridges along their mean
		SAND_SEA_STAR, // three winds: arms in every direction
	};

private:
	Vector3 world_centre; // the global position, kept on the main thread for get_world_rect on workers
	// Where.
	Vector2 size = Vector2(4096, 4096);
	real_t cell_size = 16.0;
	int seed = 0;

	// Uplift.
	real_t uplift = 2.0; // mm/yr at full strength
	real_t base_uplift = 0.1; // strength everywhere, 0..1, under the ranges and the map
	Ref<Texture2D> uplift_map;
	TypedArray<NodePath> ranges;
	real_t range_width = 800.0;
	Ref<Noise> uplift_noise;
	real_t uplift_noise_strength = 0.5;

	// Erosion.
	real_t erodibility = 2.0e-5;
	real_t area_exponent = 0.5;
	real_t hillslope_diffusion = 0.01; // m^2/yr
	real_t deposition = 0.5; // G of Yuan et al. 2019; 0 = incision only
	real_t critical_slope = 40.0; // degrees
	real_t flow_exponent = 1.0;
	real_t time_step = 20000.0; // years
	int steps = 300;
	int coarse_levels = -1; // -1: automatic
	int refine_steps = 60;
	real_t initial_roughness = 1.0; // metres
	int outlet_edges = 15;
	real_t sea_level = 0.0;
	real_t height_offset = 0.0;
	real_t max_height = 0.0; // 0 = as eroded; otherwise relief scaled so the highest point is this
	String base_height_map; // an outside heightmap (16-bit PNG, EXR, .r16/.r32): the relief instead of uplift and erosion
	Vector2 base_height_range = Vector2(0.0, 1000.0); // metres at 0 and at full scale (float maps: v -> x + v (y - x))
	String last_base_height_error;
	real_t import_pixel = 0.0; // the imported map's pixel, m (0: no map); its relief already holds every wavelength down to two of them

	// Detail: erosion filter over the simulated ground (stage 3).
	bool detail_enabled = true;
	real_t detail_wavelength = 128.0;
	int detail_octaves = 4;
	real_t detail_depth = 0.08;
	real_t detail_reach = 1.0;
	real_t detail_gully_weight = 0.5;
	real_t detail_assumed_slope = 0.6;
	real_t detail_crest = 2.0; // ridged noise on crests, times the gully amplitude
	real_t cliff_ledge_spacing = 0.0; // mean m between rock beds (thicknesses vary) stepped into faces steeper than 40 degrees; 0 = off
	real_t cliff_ledge_strength = 1.0;
	real_t cliff_ledge_armour = 0.6;

	// Tile erosion (stage 4): droplet hydraulic plus thermal erosion on a fine grid, in overlapping tiles.
	bool tile_erosion_enabled = true;
	real_t tile_erosion_spacing = 2.0; // m
	real_t tile_erosion_tile_size = 512.0; // m
	real_t tile_erosion_apron = 128.0; // m
	real_t tile_erosion_droplets = 1.0; // per cell
	real_t tile_erosion_max_depth = 15.0; // m
	real_t gully_incision = 1.0; // scale of the gullies' extra cut along the droplets' channels (0: none)
	real_t tile_erosion_rock_hardness = 0.25;

	// Geology and rivers (stage 5).
	real_t soil_production = 0.5; // mm/yr on bare rock
	real_t soil_depth_scale = 0.5; // m
	real_t max_soil_depth = 2.0; // m
	real_t talus_angle = 35.0; // degrees
	real_t talus_reach = 120.0; // m

	// Layered rock (strata): hard bands erode slower and stand in cliffs, so rivers crossing them step down in
	// knickpoints and waterfalls (docs/ideas/terrain-generation.md, "Waterfalls from rock layers").
	bool strata_enabled = true;
	real_t strata_spacing = 90.0; // m, one hard and one soft layer
	real_t strata_hard_fraction = 0.35; // share of the spacing that is hard rock
	real_t strata_hardness = 100.0; // erodibility of soft rock over hard (rock strength squared, Sklar and Dietrich 2001)
	real_t strata_cliff_angle = 75.0; // degrees, critical slope in hard rock
	real_t strata_dip = 1.0; // degrees
	real_t strata_dip_direction = 0.0; // degrees clockwise from north, the way the layers go down
	real_t strata_wobble = 12.0; // m, layer heights wander by this much
	real_t strata_channel_area = 20000.0; // m^2, drainage from which the bed's rock counts (channel heads)

	// Glaciers (docs/ideas/terrain-generation.md, "Glacial erosion"): ice from the shallow ice approximation erodes
	// troughs, cirques and overdeepened basins; ice ages alternate with the rivers, and a last glaciation after them
	// leaves its basins as lakes.
	bool glacial_enabled = true;
	real_t glacial_ela = 500.0; // m, equilibrium line altitude
	// The ice ages' ELA from the climate_recipe instead (get_climate_ela() less glacial_ela_depression); glacial_ela
	// when there is no recipe.
	bool glacial_ela_from_climate = false;
	real_t glacial_ela_depression = 900.0; // m, the ice ages' ELA under today's (LGM mid-range, Hooke 2011)
	real_t glacial_share = 0.5; // share of the run's time under ice
	real_t glacial_final = 100000.0; // years of the last glaciation, after the rivers
	real_t glacial_erosion = 1.0; // multiplier on K_g of Herman et al. 2015
	real_t glacial_sliding = 1.0; // sliding speed over depth-averaged ice speed
	bool glacial_converged = true; // the last glaciation solves its steady ice to convergence instead of fixed pseudo steps
	real_t last_glacial_residual = 0.0;
	int last_glacial_outer = 0;
	real_t glacial_rock_variation = 0.0; // spread of rock quality under the ice (log of the erosion multiplier); 0 even
	real_t glacial_rock_scale = 500.0; // m, wavelength of that variation
	real_t glacial_inflow_balance = 0.0; // m/yr of ice per m2 of each inflow's off-map catchment (0: water only)
	real_t glacial_coarse_cell = 0.0; // m, ice grid of the ice ages between river steps; 0 = the last glaciation's
	bool ice_worn_detail = true; // publish terrain_ice_flow: the detail normal smooths stoss faces, roughens lee faces, adds striations
	real_t last_glacial_eroded = 0.0;
	real_t last_glacial_ice_area = 0.0;
	real_t last_glacial_msec = 0.0;
	LocalVector<float> glacial_ice; // m, ice of the last glaciation at its end
	real_t river_runoff = 1000.0; // mm/yr, without a climate_recipe
	Ref<ClimateRecipe> climate_recipe; // rivers from rain and snowmelt (terrain_runoff.h)
	int river_month = -1; // the month build_river_paths and get_rivers use, -1 the annual mean
	real_t river_width_coefficient = 7.0; // width = coefficient * discharge^0.5
	bool publish_shader_globals = true;

	// Coast: sea along the chosen edges (or where sea_map is white), a seabed below it and beaches above it.
	int ocean_edges = 0;
	real_t coast_distance = 600.0; // m from the edge to the mean coastline
	real_t coast_roughness = 400.0; // m the coastline wanders either way
	real_t coast_wavelength = 1200.0; // m, of its largest bays and headlands
	Ref<Texture2D> sea_map;
	real_t seabed_profile = 0.1; // A in the Dean profile depth = A x^(2/3) (m^(1/3)); fine sand ~0.1
	real_t shelf_slope = 0.003; // added past the surf zone (300 m): continental shelves average about 0.1 degree (Shepard 1973)
	real_t max_sea_depth = 60.0; // m
	bool plunging_cliffs = true; // steep coasts without a beach run on below the sea (no strip at the swash line)
	real_t beach_width = 80.0; // m, mean; it varies along the coast
	real_t beach_slope = 0.03;
	// Coastal dunes (terrain_dunes.h): wind-blown sand off the beaches, on its own fine grid over the belt behind them.
	bool dunes_enabled = true;
	real_t dune_belt_width = 300.0; // m inland from the beaches
	real_t dune_cell = 2.0; // m
	real_t dune_supply = 250.0; // m3 of sand per metre of beach over the run
	int dune_steps = 1500;
	real_t dune_wind_angle = 0.0; // degrees from onshore
	real_t dune_vegetation = 1.0; // marram: 0 none (bare sand), 1 where it can grow
	bool dune_slacks = true; // a rain-fed water table under the belt stops deflation: wet slacks
	// Desert sand seas (TerrainDuneSea in terrain_dunes.h): dune fields over sand_sea_rect (none while it is empty).
	bool sand_seas_enabled = true;
	Rect2 sand_sea_rect;
	SandSeaKind sand_sea_kind = SAND_SEA_TRANSVERSE;
	real_t sand_sea_depth = 12.0; // m of sand, on average
	real_t sand_sea_wind_angle = 0.0; // degrees, the way the (mean) wind blows, from +X toward +Z
	real_t sand_sea_scale = 4.0; // m a cell; dunes come out some 25 cells apart and scale with it
	int sand_sea_steps = 300;
	real_t sand_sea_edge = 300.0; // m over which the sand thins out at the sea's edge
	bool sand_sea_compound = true; // large dunes (draa) with ordinary dunes on their flanks
	Ref<Image> sand_sea_mask; // optional: 0..1 (red) stretched over sand_sea_rect, where the sea's sand may lie
	real_t nebkha_density = 1.0;
	real_t solifluction_lobes = 1.0; // cold, wet soil slopes creep into tongues with stony fronts (0: none)
	int oasis_count = 3; // springs per sand sea, on its lowest interdune floors
	NodePath oasis_springs; // an OasisSprings3D whose pools the hollows are carved to // vegetated sand mounds on the sea's thin sand and margins (0: none)

	// Lakes: natural dams across valleys, the water behind them.
	int lake_count = 0;
	TypedArray<NodePath> lakes; // markers: a dam where each one stands (metadata "depth" overrides lake_depth; "rock_lip" or "face_slope" for a steep sill)
	// Inflows: land beyond the map that drains in at a marker (metadata "area" in km2, else inflow_area).
	TypedArray<NodePath> inflows;
	real_t inflow_area = 25.0; // km2
	LocalVector<float> inflow_cells; // m2 entering at each node of the result (empty: none)
	LocalVector<float> sill_cells; // resistant sill round an inflow, 0..1 (empty: none)
	real_t lake_depth = 20.0; // m of dam above the valley floor
	real_t lake_catchment = 2.0e5; // m^2, least drainage area at an automatic dam
	real_t lake_min_area = 10000.0; // m^2
	real_t lake_spacing = 1200.0; // m between automatic dams
	real_t lake_evaporation = 1000.0; // mm/yr off the water

	// Output.
	NodePath terrain_path;
	NodePath deformer_path;
	NodePath ground_mesh_path;

	// Result (not saved: the ground keeps it; generate() rebuilds it).
	int nx = 0;
	int ny = 0;
	LocalVector<float> heights;
	LocalVector<float> drainage;
	LocalVector<float> sediment;
	LocalVector<float> crest_weight; // per node: the detail's crest weight (see _crest_node); empty while the ground changes
	LocalVector<float> crest_rock; // per node: the crest's rocky share from its flanks' steepness (see _crest_node), baked with crest_weight
	std::atomic<bool> crest_baked{ false }; // crest_weight and crest_rock hold the current ground (readers on other threads check it once)
	LocalVector<float> alluvium_reach; // alluvium depth (to 0.5 m) carried past the deposit's edge; fades the detail
	LocalVector<float> uplift_field;
	LocalVector<float> soil;
	LocalVector<float> rock;
	LocalVector<float> talus;
	LocalVector<float> scree_sorting; // 0 at a talus apron's apex, 1 at its toe (fall sorting)
	LocalVector<float> beach; // 1 on the beach face, fading over the backshore; 0 inland and where no beach
	LocalVector<float> coast_exposure; // 0 sheltered to 1 open to the sea's waves, within coast_exposure_reach of the sea
	LocalVector<float> hardness; // 0 soft .. 1 hard rock at the surface (strata)
	LocalVector<float> strata_shift; // per cell: the band coordinate minus the height (a band's base is at L * spacing - shift)
	LocalVector<int32_t> receivers;
	LocalVector<float> channel_area; // D8 drainage area along the receivers, for the rivers
	// Water: per cell 0 dry, 1 sea, 2 + k lake k; the depth of water over the ground; the rivers' routing (lakes and
	// the sea end them; a lake's outflow starts at its outlet carrying its whole catchment).
	LocalVector<int32_t> water_body;
	LocalVector<float> water_depth;
	LocalVector<float> lake_rim; // the level of a lake within three cells, NaN elsewhere
	// Falls over hard rock: the face stands vertical (the caprock lip, Gilbert 1907; Haviv et al. 2010), sharper than
	// the grid can hold, so _ground steps the ground there.
	struct FallLip {
		Vector2 origin; // the lip cell the rivers left, world x z (get_waterfalls matches on it)
		Vector2 top; // where the step starts: the lip cell, or the worn-back lip at a gorge's head
		Vector2 dir; // downstream, unit
		real_t run = 0.0; // m from the lip cell to the foot cell
		real_t h_top = 0.0, h_bottom = 0.0;
		real_t half_width = 0.0; // m held vertical either side of the river's line
		bool notch = false; // a tall fall: the face is left as it stands and only a notch is cut at the lip
	};
	// Plunge pools at the foot of falls (Mason and Arumugam 1985 depth, Pagliara et al. 2006 shape).
	struct PlungePool {
		Vector2 top; // the fall's lip cell, to match it in get_waterfalls
		Vector2 center;
		Vector2 dir; // downstream, unit
		real_t radius = 0.0, depth = 0.0, foot = 0.0; // the floor is foot - depth at the centre
	};
	// Gorges below falls whose lip has worn back upstream (knickpoint retreat).
	struct Gorge {
		Vector2 origin; // the lip cell the rivers left
		LocalVector<Vector2> points; // new lip first, down to the old foot
		real_t half_width = 3.0;
		real_t floor_top = 0.0, floor_bottom = 0.0, length = 0.0;
	};
	double gorge_age = 0.0; // years of lip retreat; 0 none
	double moraine_age = 2000.0; // years the last glaciation's margins stood still, building moraines; 0 none
	double last_moraine_volume = 0.0; // m3 of debris the last generate() laid in moraines
	double scree_age = 10000.0; // years cliffs have shed scree onto cones at their feet; 0 none
	double last_scree_volume = 0.0; // m3 of scree the last generate() laid
	LocalVector<float> scree_cover, till_cover; // m of scree and of moraine till laid on each cell, for the materials
	double meander_age = 3000.0; // years the rivers on flat alluvial floors have meandered; 0 none
	int last_meander_count = 0; // reaches meandered by the last generate()
	int last_oxbow_count = 0;
	double outwash_age = 10000.0; // years the glacial outwash rivers have braided; 0 none
	int last_braid_count = 0;
	double gorge_rate = 0.013; // m a year per sqrt(m3/s)
	LocalVector<Gorge> gorges;
	bool fall_lips = true;
	bool plunge_pools = true;
	// Spring lines (docs/ideas/steep-ranges.md, "Falls that start on the face"): groundwater perched on the soft rock
	// under each hard band runs down the band's base and leaves where the base crops out on a slope.
	bool spring_lines = true;
	real_t spring_infiltration = 0.75; // share of the water yield that soaks into a hard band where it crops out: base flow index of permeable sandstone, 0.70 to 0.80 (Low Flow Studies Report 3, 1980, table 3.3)
	real_t spring_recession = 60.0; // days, the aquifer's recession constant (Q = S / k); measured 23 to 333 (Gargini et al. 2021)
	real_t spring_min_discharge = 0.0005; // m3/s, mean (0.5 l/s): less is a seep that only darkens the rock
	struct ContactSpring {
		Vector3 position; // on the ground where the band's base crops out
		Vector2 direction; // horizontal, the way the water leaves (down the ground)
		int band = 0;
		float months[12] = {};
		float mean = 0.0f;
		float recharge_area = 0.0f; // m2
		int cell = -1;
	};
	mutable LocalVector<ContactSpring> spring_cache;
	mutable bool spring_cache_valid = false;
	mutable Mutex spring_mutex;
	void _build_springs() const;
	void _spring_falls(Array &r_out, real_t p_min_height) const;
	void _spring_record(Dictionary &r_river, const double *p_delivered, const WorldResurgence &p_spring) const;
	bool fan_backfill = true;
	int last_slots_filled = 0;
	LocalVector<FallLip> lips;
	LocalVector<PlungePool> pools;
	LocalVector<LocalVector<int>> lip_buckets; // per LIP_BUCKET-metre square of the result
	// Meandered channels (world x, z), cut into the full-resolution ground and followed by the rivers' points.
	struct Channel {
		LocalVector<Vector2> points;
		LocalVector<real_t> bed; // bed height at each point
		LocalVector<real_t> dep; // channel depth at each point (eased in and out at the ends)
		// A drawn river's falls (TerrainRiver3D step pools): 1 where the segment ending at a point drops over a lip, so the
		// bed holds its height and falls in a near-vertical face at the segment's end instead of ramping down it.
		LocalVector<uint8_t> fall;
		// Extra bank run at each point (m, empty: none): where the channel is cut below its bankfull top (a bump the
		// never-rising bed went through) the banks lie back over this much more than the half width.
		LocalVector<real_t> bank;
		// How hard the course bends at each point (empty: straight): the bed's tilt across the channel, a = A (W / 2) / R
		// (Engelund 1974, scour factor A = 4), -1 to 1 with the sign of the turn (cross product of the course before and
		// after): a bend's deepest water runs under its outer bank, a cut bank, while a point bar slopes in gently from
		// the inner one.
		LocalVector<real_t> bend;
		// A meandered reach (_river_planform, empty: none): each point's move off the low line it was routed on, and the
		// meander's local amplitude there, so _channel_corridor keeps the whole belt the bends sweep.
		LocalVector<Vector2> meander;
		LocalVector<real_t> belt_amp;
		real_t belt_max = 0.0;
		real_t bank_max = 0.0;
		real_t half_width = 5.0, depth = 1.0;
		bool reach = false; // the river's course (else an oxbow)
		int foot_cell = -1; // a reach's last cell: the river's course below it is cut once the rivers are routed
		// A braidplain (outwash_age): relief rows along the points, braid_cols across braid_half each side, added to
		// the ground; braid_thread marks the water's thread through one (its bed relative to the floor until final).
		LocalVector<float> braid;
		int braid_cols = 0;
		real_t braid_half = 0.0;
		bool braid_thread = false;
		LocalVector<float> stage_rel; // a braidplain's mean-flow water surface over its floor, per row
		LocalVector<real_t> stage; // the same in world height once the ground is final
		int head_cell = -1; // the river cell at the plain's head (its discharge)
	};
	static constexpr real_t CHANNEL_BUCKET = 32.0;
	static constexpr real_t FALL_FACE = 0.4; // a drawn river's fall face, metres along the course (Channel.fall)
	LocalVector<Channel> channels;
	LocalVector<LocalVector<int>> chan_buckets;
	int chan_bx = 0, chan_bz = 0;
	LocalVector<int32_t> channel_of_cell; // the channel cut through each cell, -1 none
	float _apply_channels(real_t p_x, real_t p_z, float p_g) const;
	// A river's working corridor (_channel_corridor): full within CHANNEL_CORRIDOR_IN half widths of a cut channel's
	// centre (its bank plus two bankfull widths), none past CHANNEL_CORRIDOR_OUT.
	static constexpr real_t CHANNEL_CORRIDOR_IN = 5.0;
	static constexpr real_t CHANNEL_CORRIDOR_OUT = 6.0;
	float _channel_corridor(real_t p_x, real_t p_z, real_t *r_radius = nullptr) const;
	void _river_planform(const LocalVector<Vector2> &p_pts, const LocalVector<Vector2> &p_perp, const LocalVector<int> &p_pick, int p_r, const LocalVector<real_t> &p_width, const LocalVector<real_t> &p_s, LocalVector<real_t> &r_off, int p_sub, LocalVector<real_t> &r_sub) const;
	void _bucket_channels();
	void _cut_tails();
	// The mean-flow water surface over each river cell cut by _cut_river_channels (NaN elsewhere): the rivers' points
	// stand on it rather than on the ground (the channel's bed).
	LocalVector<float> river_stage;
	LocalVector<float> river_cut_half; // the channel's half width over those cells
	LocalVector<Vector2> river_snap; // how far the channel moved its course point over those cells, onto the eroded low line
	// A meandered reach's finer points from each cell to the next along it (river_course_to), for the water's course.
	LocalVector<LocalVector<Vector2>> river_course;
	LocalVector<int32_t> river_course_to;
	// The mean-flow surface at each of those finer points (the cut's own profile along them; NaN-free, empty off them).
	LocalVector<LocalVector<float>> river_course_stage;
	void _cut_river_channels();
	int lip_bx = 0, lip_bz = 0;
	void _wait_ground_readers();
	void _bake_lips(bool p_same_rivers = false); // p_same_rivers: the water is as at the last call (touch-ups)
	Array lips_rivers; // the rivers the last _bake_lips read (cells and widths)
	float _apply_lips(real_t p_x, real_t p_z, float p_g) const;
	LocalVector<float> lake_rim_weight; // how firmly the ground holds that level: 1 within a cell, 0 at three
	LocalVector<int32_t> river_receivers;
	LocalVector<float> river_area;
	// Water balance on the climate grid (side runoff_n, runoff_f fine cells per side): per cell 12 monthly runoff (mm),
	// 12 snow water equivalents (mm), precipitation (mm a year), annual and winter shortwave (W/m2), surface height.
	LocalVector<float> runoff_fields;
	int runoff_n = 0;
	int runoff_f = 1;
	double runoff_mean = 0.0; // mm a year over land
	double runoff_msec = 0.0;
	// Monthly discharge (m^3/s, 12 per cell) of channel cells (river area of RUNOFF_MIN_CELLS cells or more).
	LocalVector<int32_t> flow_index;
	LocalVector<float> flows;
	struct LakeInfo {
		real_t level = 0.0;
		real_t bed = 0.0;
		int32_t outlet = -1;
		int32_t dam = -1;
		real_t catchment = 0.0;
		bool endorheic = false;
		int cells = 0;
		LocalVector<int32_t> outflow; // over a col: outlet down to where it drains away
		Vector2i lo;
		Vector2i hi;
	};
	LocalVector<LakeInfo> lake_info;
	bool has_sea = false;
	float sea_bottom = 0.0f;
	ObjectID sea_node;
	LocalVector<ObjectID> lake_nodes;
	void _build_sea_mask(LocalVector<uint8_t> &r_sea) const;
	void _shape_coast(const LocalVector<uint8_t> &p_sea);
	void _coast_exposure(const LocalVector<uint8_t> &p_sea, const double *p_to_sea);
	float _coast_exposure_cell(const uint8_t *p_sea, int p_i) const;
	static void _coast_exposure_task(void *p_userdata, uint32_t p_index);
	void _make_lakes(const LocalVector<uint8_t> &p_sea);
	// p_want marks the cells that make a basin a lake (none: the cells the last glaciation's ice covered).
	void _basin_lakes(std::vector<uint8_t> &r_taken, const uint8_t *p_want = nullptr, double p_min_area = -1.0);
	// Touch-ups: TerrainBrush3D nodes under the generator, applied to the ground generate() made, the water re-solved.
	LocalVector<float> heights_generated; // the ground as generate() left it, before the touch-ups
	LocalVector<int32_t> receivers_generated;
	LocalVector<float> channel_area_generated; // the drainage area before the touch-ups
	LocalVector<int32_t> water_body_generated;
	LocalVector<LakeInfo> lakes_generated;
	LocalVector<Channel> channels_generated; // before the river tails were cut
	LocalVector<float> touch_mask; // per cell: the mask of the brushes that moved it (the tile erosion fades there)
	LocalVector<float> touch_flat; // per cell: the mask of the flatten brushes (the erosion detail fades there)
	// Sculpt layers (TerrainSculptLayer3D, editor-tools.md E): their offsets at the grid's nodes went into the touch-ups;
	// the ground adds what lies between the nodes (each layer's offset less the nodes' interpolated sum).
	struct SculptFine {
		Ref<Image> image; // RF, metres before scale
		Rect2 rect;
		float scale = 1.0f;
		float at(real_t p_x, real_t p_z) const;
	};
	LocalVector<SculptFine> sculpt_fine;
	LocalVector<float> sculpt_nodes;
	Dictionary touch_stages; // the last touch-up pass, ms a stage
	int last_touch_cells = 0;
	int last_touch_lakes = 0;
	double last_touch_msec = 0.0;
	double touch_wait = -1.0;
	// Where the pending touch-ups changed (brush and stroke areas, world x, z); touch_all when not known.
	Rect2 touch_pending;
	bool touch_all = false;
	bool last_touch_water_same = false; // the last pass left the rivers, lakes and sea as they were
	bool touching_up = false; // inside apply_touch_ups: the ground changes in place, its size and grids stay
	Rect2 last_touch_rect; // what the last touch-up pass changed (ground and water); empty: everything
	struct SprayFall {
		Vector3 top, impact;
		real_t h, reach, peak, ext;
		int x0, x1, z0, z1;
	};
	LocalVector<SprayFall> spray_falls; // the falls the spray map was baked from, for strokes away from the rivers
	void _brushes(LocalVector<class TerrainBrush3D *> &r_out, Node *p_node = nullptr) const;
	// Drawn rivers (TerrainRiver3D, editor-tools.md F): their channels join the touch-ups; the auto water lays a river
	// along each (points on the bed, spring to mouth).
	struct DrawnRiver {
		PackedVector3Array points;
		PackedFloat32Array widths;
		real_t discharge = 1.0;
		ObjectID node;
	};
	LocalVector<DrawnRiver> drawn_rivers;
	// What the drawn rivers lowered the grid by (metres, >= 0; empty: nothing). The grid nodes are lowered so the water
	// routes along a drawn river, but the ground drawn at full resolution adds it back: bilinear over a 16 m cell, a
	// node lowered to the bed sagged the ground metres deep well outside the channel. The channel's own cut
	// (Channel, _apply_channels) carves the river there instead.
	LocalVector<float> drawn_lift;
	// The grid as the full-resolution ground reads it: heights plus drawn_lift.
	_FORCE_INLINE_ float _ground_base(real_t p_x, real_t p_z) const {
		const float b = _sample(heights, p_x, p_z);
		return drawn_lift.is_empty() ? b : b + _sample(drawn_lift, p_x, p_z);
	}
	void _drawn_river_nodes(LocalVector<class TerrainRiver3D *> &r_out, Node *p_node = nullptr) const;
	void _carve_drawn_rivers(LocalVector<Channel> &r_cut); // lowers heights, fills drawn_rivers
	static float _channel_target(const Channel &p_ch, const Vector2 &p_at, float p_g);
	void _touch_up();
	void _clear_layers();
	struct InflowPoint {
		Vector2 position;
		double area = 0.0; // m2
		double sill = 0.0; // m radius of resistant rock round the entry (0: none)
		double level = NAN; // height (eroded metres) the sill is not worn below
		double erosion = 1.0; // share of the area that erodes (1: all; 0: water only)
		double slope = 0.0; // > 0: an apron of rock falling away past the sill radius at this rise over run
		Vector2 side; // the apron's half plane (zero: all round)
	};
	LocalVector<InflowPoint> _inflow_points() const;
	void _guides(LocalVector<class TerrainGuide3D *> &r_out, Node *p_node = nullptr) const;
	void _inflow_grid(const LocalVector<InflowPoint> &p_points, int p_nx, int p_ny, double p_dx, const uint8_t *p_outlet, LocalVector<double> &r_area, LocalVector<double> &r_sill, LocalVector<double> &r_level, LocalVector<double> *r_water) const;
	void _route_rivers();
	float _water_fade(real_t p_x, real_t p_z) const;
	Ref<ArrayMesh> _lake_outline(int p_lake, const Vector3 &p_origin) const;
	static double _marker_face_slope(const Node3D *p_marker);
	Vector3 _lake_center(int p_lake) const;
	Ref<ImageTexture> geology_texture;
	Ref<ImageTexture> detail_keep_texture; // share of the erosion detail kept, per node (_bake_detail_keep)
	// Interdune floors on the dune belts and sand seas, 0..1 per node; -1 off them (_bake_sand_interdune, for the
	// materials' dune-scale tone: the coarse lag and granule ripples on the floors between dunes, rubefaction).
	LocalVector<float> sand_interdune;
	Ref<ImageTexture> sand_interdune_texture;
	bool sand_interdune_dirty = true;
	void _bake_sand_interdune();
	// The dunes' loose sand share 0..1 on their own grid (_bake_dune_cover_map), finer than the geology's: a hummock a
	// geology cell or two across would otherwise take the soil round it on its top.
	Ref<ImageTexture> dune_cover_texture;
	Vector4 dune_cover_rect;
	bool dune_cover_dirty = true;
	void _bake_dune_cover_map();
	// Static spray potential of the falls (0..1) on its own finer grid over the result (_bake_spray). Sparse
	// (docs/ideas/steep-ranges.md, "Spray map: sparse blocks and a window"): the grid is cut into SPRAY_BLOCK² blocks and
	// only those a fall's reach touches hold cells (spray_block_at: index into spray, -1 for an empty block that
	// reads 0). The texture is the whole grid when it fits SPRAY_WINDOW² cells, else a window of that many cells round
	// the camera (spray_win_x0/z0, block aligned), copied from the blocks when the camera moves a quarter of it.
	static constexpr int SPRAY_BLOCK = 64;
	static constexpr int SPRAY_WINDOW = 2048;
	real_t spray_cell = 4.0;
	int spray_nx = 0, spray_ny = 0;
	int spray_bx = 0, spray_bz = 0;
	LocalVector<int32_t> spray_block_at;
	LocalVector<float> spray;
	Ref<ImageTexture> spray_texture;
	bool spray_window = true;
	int spray_win_x0 = 0, spray_win_z0 = 0, spray_win_nx = 0, spray_win_nz = 0;
	Vector2 spray_focus = Vector2(1e30, 1e30);
	float *_spray_block(int p_x, int p_z) {
		const int32_t b = spray_block_at[(p_z / SPRAY_BLOCK) * spray_bx + p_x / SPRAY_BLOCK];
		return b < 0 ? nullptr : spray.ptr() + b;
	}
	float _spray_cell(int p_x, int p_z) const {
		const int32_t b = spray_block_at[(p_z / SPRAY_BLOCK) * spray_bx + p_x / SPRAY_BLOCK];
		return b < 0 ? 0.0f : spray[b + (p_z % SPRAY_BLOCK) * SPRAY_BLOCK + p_x % SPRAY_BLOCK];
	}
	bool _spray_ok() const { return spray_nx >= 2 && spray_block_at.size() == uint32_t(spray_bx * spray_bz) && spray_bx > 0; }
	Ref<Image> _spray_image(int p_x0, int p_z0, int p_nx, int p_nz) const;
	void _spray_window_update(const Vector3 &p_focus, bool p_force = false);
	Ref<ImageTexture> ice_flow_texture; // rg flow direction, b wear (ice_worn_detail)
	// Sky occlusion of the ground (_bake_sky): sky view factor and bent normal on their own grid over the result.
	bool sky_occlusion = true;
	real_t sky_cell = 8.0;
	real_t sky_distance = 4000.0;
	int sky_nx = 0, sky_ny = 0;
	LocalVector<float> sky_vis;
	LocalVector<uint8_t> sky_horizon; // TerrainSky::DIRECTIONS per node
	LocalVector<float> sky_sh; // 9 per node: the seen sky's harmonics over the whole sky's first
	float sky_full[9] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 }; // the whole sky's harmonics over its first
	float sky_below = 0.0f; // the mean light of the sky's lower half, over the same
	Ref<Texture2DArray> sky_texture; // three layers of RGBA half: harmonics 0-3, 4-7, 8
	// The level ground's albedo (WorldGroundColorProvider) over the sky grid's rectangle: the light the ground reflects
	// (docs/ideas/terrain-material.md, "Light from the ground"). Filled a slice a frame once a provider answers, and again
	// when its colours change.
	static constexpr int GROUND_ALBEDO_SIDE = 257; // texels a side at most
	static constexpr int GROUND_ALBEDO_FIRST = 4096; // texels a frame while the world comes in (about 10 us each on one thread)
	static constexpr int GROUND_ALBEDO_SLICE = 512; // and later, when its colours change
	Ref<ImageTexture> ground_albedo_texture;
	LocalVector<Color> ground_albedo; // being filled
	int ground_albedo_done = 0; // texels of it
	Vector2i ground_albedo_size;
	uint32_t ground_albedo_version = 0; // WorldContracts::get_ground_color_version() of the last fill
	double ground_albedo_wait = 0.0;
	static void _ground_albedo_node(void *p_self, uint32_t p_index);
	void _ground_albedo_poll(double p_delta);
	double last_sky_msec = 0.0;
	double last_sky_light_msec = 0.0;
	// Large worlds (docs/ideas/steep-ranges.md, "Sky occlusion near the camera"): when the whole world at sky_cell
	// would be over SKY_FULL_NODES nodes, the whole-world grid is baked at sky_far_cell instead and a window of
	// sky_cell nodes, SKY_WINDOW tiles of SKY_TILE nodes a side, follows the camera (a clipmap: Tanner et al. 1998).
	// Tiles sit in a texture array by their index modulo the window (toroidal), so a move redoes only the new ones.
	static constexpr int64_t SKY_FULL_NODES = 16 * 1024 * 1024;
	static constexpr int SKY_TILE = 128;
	static constexpr int SKY_WINDOW = 8;
	static constexpr int SKY_APRON = 128; // nodes of fine heights round a tile; farther the whole-world grid's
	real_t sky_far_cell = 32.0;
	real_t sky_grid_cell = 8.0; // the whole-world grid's cell as baked
	struct SkyNearSlot {
		Vector2i tile = Vector2i(INT_MIN, INT_MIN); // the tile held, by index from result_rect.position
		LocalVector<uint8_t> horizon;
		LocalVector<float> vis;
	};
	bool sky_near = false; // the window is in use (a large world)
	SkyNearSlot sky_slots[SKY_WINDOW * SKY_WINDOW];
	Vector2i sky_near_lo = Vector2i(INT_MIN, INT_MIN); // the first tile of the window drawn now
	Vector2i sky_near_want = Vector2i(INT_MIN, INT_MIN); // the first tile of the window asked for
	struct SkyNearJob {
		const TerrainGenerator3D *gen = nullptr;
		LocalVector<Vector2i> tiles;
		LocalVector<SkyNearSlot> out;
		String cache_base;
		Vector2i lo; // the window these tiles complete
	};
	SkyNearJob *sky_near_job = nullptr;
	WorkerThreadPool::GroupID sky_near_group = -1;
	String sky_near_cache_base;
	Ref<Texture2DArray> sky_near_texture;
	Vector<uint8_t> sky_near_layers[3]; // the texture's layers as uploaded (RGBA half)
	TerrainSky::SkyBins sky_bins; // the sky light as last applied (new tiles are shaded with it)
	bool sky_bins_set = false;
	static void _sky_near_tile(void *p_job, uint32_t p_index);
	void _sky_near_launch();
	void _sky_near_finish(bool p_wait);
	void _sky_near_shade(int p_slot);
	void _sky_near_upload();
	Rect2 _sky_near_rect() const;
	// Far sun shadows (docs/ideas/terrain-material.md, "Far sun shadows"): the ground's horizon toward the sun on a
	// grid turned to the sun's azimuth, redone when the azimuth moves.
	bool sun_shadows = true;
	NodePath sun_light; // a DirectionalLight3D; empty: the first one in the scene
	ObjectID sun_light_found;
	double sun_poll_wait = 0.0;
	double sun_search_wait = 0.0;
	real_t sun_azimuth_done = -1000.0; // radians; far off: not built
	LocalVector<float> sun_heights; // the sky grid's heights (sky_nx x sky_ny, sky_cell apart)
	Ref<ImageTexture> sun_horizon_texture;
	Vector4 sun_horizon_frame; // (to the sun x, z, s0, t0)
	Vector4 sun_horizon_size; // (span along s, across t, 1 on)
	double last_sun_horizon_msec = 0.0;
	static void _sun_horizon_lines(void *p_job, uint32_t p_part);
	void _sun_poll(double p_delta);
	// The far sun shadows' fine window on a large world (docs/ideas/steep-ranges.md, "Far sun shadows near the
	// camera"): SUN_WINDOW m a side round the camera at sky_cell, in the sun's frame. Each line is marched on the
	// whole-world grid from the world's sun side up to the window, then on fine heights across it (a two-level
	// horizon, as the sky window's), built on a worker and redone when the camera has moved a quarter of the window
	// or the sun's azimuth changed.
	static constexpr real_t SUN_WINDOW = 8192.0;
	struct SunNearJob {
		const TerrainGenerator3D *gen = nullptr;
		Vector2 d; // to the sun in plan
		Vector2 centre;
		real_t az = 0.0;
		real_t world_s_hi = 0.0; // the world's sun-side extent along d
		Vector4 frame;
		Vector4 size;
		int ns = 0;
		int nt = 0;
		Vector<float> out;
		LocalVector<float> fine; // heights over the window's bounding box
		Vector2 fine_o;
		int fine_w = 0;
		int fine_h = 0;
	};
	SunNearJob *sun_near_job = nullptr;
	WorkerThreadPool::TaskID sun_near_task = WorkerThreadPool::INVALID_TASK_ID;
	Ref<ImageTexture> sun_near_texture;
	Vector4 sun_near_frame;
	Vector4 sun_near_size;
	Vector2 sun_near_centre = Vector2(1e30, 1e30);
	real_t sun_near_azimuth = -1000.0;
	Vector2 sun_dir_done; // to the sun in plan, as last built
	static void _sun_near_run(void *p_job);
	static void _sun_near_lines(void *p_job, uint32_t p_part);
	void _sun_near_update(const Vector3 &p_focus);
	void _sun_near_finish(bool p_wait);
	void _sun_near_reset();
	bool sun_shadow_window = true;
	// The sky light, read back from an environment's sky now and then (sky_light_source).
	NodePath sky_light_source;
	// Guide preview: a coarse run (guide_preview_scale times the cell size) a moment after a guide changes.
	bool guide_preview = true;
	// A saved scene sets itself up (docs/ideas/editor-tools.md, A): the ground is generated when the node is ready, in
	// the editor and in the game, unless a script has generated it first; the sea, lakes and rivers are then built as
	// internal children (not saved), rivers from water_river_min_area up.
	bool generate_on_ready = true;
	bool cache_stages = true; // the erosion run, the falls and the droplet tiles in the world cache
	bool water_on_ready = true;
	bool knob_regenerate_queued = false;
	void _knob_changed();
	void _knob_regenerate();
	real_t water_river_min_area = 1500000.0;
	ObjectID auto_water; // the internal holder of the water generate_on_ready built
	void _auto_generate();
	void _auto_water();
	real_t guide_preview_scale = 4.0;
	double preview_wait = -1.0;
	double last_preview_msec = 0.0;
	real_t sky_light_interval = 2.0;
	double sky_light_wait = 0.0;
	bool sky_light_pending = false; // A panorama readback is under way (_sky_light_ready()).
	PackedFloat32Array sky_light_last; // the last panorama used, to skip updates when the sky has not changed
	void _bake_sky();
	void _upload_sky();
	static void _sky_light_row(void *p_job, uint32_t p_row);
	void _sky_light(const void *p_bins);
	void _sky_light_poll(double p_delta);
	void _sky_light_ready(const Ref<Image> &p_pano);
	void _bake_spray(const Rect2 &p_area = Rect2(), bool p_falls_same = false);
	void _splat_spray(int p_x0, int p_x1, int p_z0, int p_z1);
	// Tile erosion result on its own grid (tile_nx x tile_nz nodes from result_rect's corner, tile_cell apart).
	int tile_nx = 0;
	int tile_nz = 0;
	real_t tile_cell = 1.0;
	LocalVector<float> tile_delta; // eroded minus input ground
	LocalVector<float> tile_input; // the input ground at the tile grid's nodes (the detailed ground, _ground_detail)
	LocalVector<float> tile_flow;
	LocalVector<float> tile_deposit;
	// The droplets' flow (cells upslope, roughly) and deposit depth (m) on the tile grid, R16F + G16F, for the
	// material's rills and gullies (global terrain_tile_flow_map; terrain_tile_flow_rect, a zero rect when off).
	Ref<ImageTexture> tile_flow_texture;
	void _bake_tile_flow_texture();
	real_t _gully_channel(real_t p_x, real_t p_z, real_t p_normal_y) const;
	float _gully_cut(real_t p_x, real_t p_z) const;
	double last_tile_erosion_msec = 0.0;
	double last_water_msec = 0.0;
	struct TileJob {
		TerrainGenerator3D *gen;
		int tiles_x;
		int core; // cells
		int apron; // cells
		LocalVector<LocalVector<float>> *results; // per tile: delta, flow, deposit, interleaved by 3
	};
	static void _erode_tile(void *p_job, uint32_t p_tile);
	void _erode_tiles();
	// The tile grid's channels: eroded minus input, flow, deposit, input.
	enum TileChannel {
		TILE_DELTA,
		TILE_FLOW,
		TILE_DEPOSIT,
		TILE_INPUT,
	};
	float _tile_sample(int p_channel, real_t p_x, real_t p_z) const;
	bool _tile_on() const { return tile_lazy || (tile_nx > 1 && tile_delta.size() == uint32_t(tile_nx * tile_nz)); }
	// Droplet tiles on demand (docs/ideas/steep-ranges.md, "Droplet erosion tiles on a large world"): past
	// tile_erosion_on_demand_side nodes a side (16384 by default, where the flow texture is skipped as well) generate() keeps no tile results; a
	// tile is eroded the first time a point it blends into is read, and the blended core of each tile (a block) is
	// kept in a small pool. The values are the same bytes as the whole-world pass gives. The whole-world stages after
	// the tiles (dunes to the sky's far grid) and readers inside a FarRead scope read the ground without the droplets'
	// cut, so they never erode the whole world.
	int tile_erosion_on_demand_side = 16384;
	static constexpr int TILE_POOL_BLOCKS = 256;
	static constexpr int TILE_POOL_RAWS = 64;
	bool tile_lazy = false;
	bool tile_far_pass = false;
	int tile_core = 0;
	int tile_apron = 0;
	int tile_tiles_x = 0;
	int tile_tiles_z = 0;
	uint32_t tile_lazy_id = 0;
	struct TileSlot {
		Mutex lock;
		bool ready = false;
		LocalVector<float> v;
		uint64_t used = 0;
	};
	mutable Mutex tile_pool_lock;
	mutable HashMap<uint32_t, std::shared_ptr<TileSlot>> tile_raws;
	mutable HashMap<uint32_t, std::shared_ptr<TileSlot>> tile_blocks;
	mutable uint64_t tile_clock = 0;
	std::shared_ptr<TileSlot> _tile_slot(HashMap<uint32_t, std::shared_ptr<TileSlot>> &p_pool, uint32_t p_key, int p_max) const;
	void _erode_tile_raw(int p_tx, int p_tz, LocalVector<float> &r_out) const;
	void _tile_block_build(int p_bx, int p_bz, LocalVector<float> &r_out) const;
	bool _droplets_skipped() const;
	// The dunes' result on their grid (dune_nx x dune_nz nodes from dune_origin, dune_grid_cell apart).
	int dune_nx = 0;
	int dune_nz = 0;
	Vector2 dune_origin;
	real_t dune_grid_cell = 2.0;
	LocalVector<float> dune_sand; // m of sand
	LocalVector<float> dune_plants; // 0..1 marram cover
	LocalVector<float> dune_cover; // 0..1 loose sand at the surface, per node of the result (the geology's sand)
	LocalVector<float> dune_water_table; // the mean water table under the belt, m, per node of the result (NaN: none)
	void _dune_water_table(const double *p_to_face, double p_belt);
	double last_dune_msec = 0.0;
	double last_dune_volume = 0.0;
	double last_dune_max = 0.0;
	struct DuneJob;
	static void _dune_tile(void *p_job, uint32_t p_tile);
	void _build_dunes();
	float _dune_sample(const LocalVector<float> &p_grid, real_t p_x, real_t p_z) const;
	// The sand sea's result on its grid (sea_nx x sea_nz nodes from sea_origin, sea_cell apart).
	int sea_nx = 0;
	int sea_nz = 0;
	Vector2 sea_origin;
	real_t sea_cell = 4.0;
	Vector2 sea_brink_dir; // the dune-building wind (one-wind seas: transverse, barchan); zero: no brink sharpening
	LocalVector<float> sea_sand; // m of sand
	LocalVector<float> sea_cover; // 0..1 loose sand at the surface, per node of the result
	double last_sand_sea_msec = 0.0;
	double last_sand_sea_max = 0.0;
	static void _sand_sea_band(void *p_sea, uint32_t p_band);
	static void _sand_sea_shear(void *p_sea, uint32_t p_part);
	void _build_sand_sea();
	float _sea_sample(real_t p_x, real_t p_z) const;
	LocalVector<float> sea_mask; // sand_sea_mask resampled on the sea's grid (empty: no mask)
	// Nebkhas (docs/ideas/dunes.md, "Nebkhas"): mounds of sand held by a shrub, each a dome round the plant and a
	// tail downwind, bucketed for get_height.
	struct Nebkha {
		Vector2 pos;
		float height = 0.0f; // m at the plant
		float radius = 0.0f; // m, the dome's
		float tail = 0.0f; // m from the plant to the tail's end, downwind
	};
	LocalVector<Nebkha> nebkhas;
	// Oases (docs/ideas/dunes.md, "Oases"): springs on the sand seas' lowest interdune floors, and hollows carved to
	// the pools OasisSprings3D sizes for them.
	struct Oasis {
		Vector2 centre;
		float level = 0.0f; // the still water's height
		float radius[128]; // the pool's outline, at even angles from +X toward +Z
		float bank[128]; // the same, smoothed round the pool: the bank's contours follow it, so no outline jag runs out as a ray
		LocalVector<Vector4> runnels; // (angle at the shore, how far in it reaches as a share of the shore, width m, depth m)
		float reach = 0.0f; // m from the centre the hollow reaches
		uint32_t seed = 0;
		PackedVector3Array vents;
	};
	LocalVector<Vector4> springs_found; // (x, level, z, discharge 0 = the pools' default)
	LocalVector<Oasis> oases;
	void _place_springs();
	void _carve_oases();
	float _oasis_height(real_t p_x, real_t p_z, float p_ground) const;
	LocalVector<LocalVector<uint32_t>> neb_buckets;
	int neb_bx = 0;
	int neb_bz = 0;
	Vector2 neb_origin;
	Vector2 neb_dir; // downwind
	void _build_nebkhas();
	float _nebkha_sample(real_t p_x, real_t p_z) const;
	// Solifluction lobes (docs/ideas/ground-detail.md, "Stony cold slopes and solifluction lobes"): tongues of
	// creeping soil on cold, wet slopes, each a tread thickening downslope to a steep front, bucketed for get_height.
	struct Lobe {
		Vector2 pos; // the front's middle
		Vector2 fall; // downslope (unit)
		float height = 0.0f; // m, the front's riser
		float half = 0.0f; // m, half the width
		float length = 0.0f; // m, the tread behind the front
		float bulge = 0.0f; // m the front's middle runs ahead of its sides
		float run = 0.0f; // m, the riser's run past the front
	};
	LocalVector<Lobe> lobes;
	LocalVector<LocalVector<uint32_t>> lobe_buckets;
	int lobe_bx = 0;
	int lobe_bz = 0;
	Vector2 lobe_origin;
	void _build_lobes();
	// x the lobes' added thickness (m), y the front (0..1: the riser, its crest and toe), z the tread (0..1).
	Vector3 _lobe_sample(real_t p_x, real_t p_z) const;
	real_t _sea_cubic(real_t p_gx, real_t p_gz) const;
	// The cliff ledges' state at a point (get_ledge_lips): bed coordinate q (bed units), the bed's boundaries b0 <= q <
	// b1, the mean spacing (m), the bed's hardness and the ledges' weight there (0..1), the gradient the ledges read.
	struct LedgeProbe {
		bool valid = false;
		double q = 0.0, b0 = 0.0, b1 = 0.0, spacing = 0.0, hard = 0.0, weight = 0.0, gx = 0.0, gz = 0.0;
	};
	float _ground_detail(real_t p_x, real_t p_z, LedgeProbe *r_ledge = nullptr) const;
	LedgeProbe _ledge_probe(real_t p_x, real_t p_z) const;
	bool result_deposition = false; // the last generate() deposited (alluvium smooths the detail)
	Rect2 result_rect; // where the last generate() ran; the result stays there if the node moves
	real_t result_cell = 1.0;
	float result_min = 0.0f;
	float result_max = 0.0f;
	double last_generate_msec = 0.0;
	double last_write_msec = 0.0;
	int last_steps = 0;
	int64_t last_deposition_passes = 0;
	int last_coarse_levels = 0;
	real_t last_change = 0.0;

	void _build_uplift(LocalVector<double> &r_uplift) const;
	float _sample(const LocalVector<float> &p_grid, real_t p_x, real_t p_z) const;
	Ref<Image> _grid_image(const LocalVector<float> &p_grid) const;
	Node *_get_terrain_node() const;
	// The final ground at a world point: simulated (bicubic) plus the detail filter.
	float _ground(real_t p_x, real_t p_z, real_t p_belt = 0.0) const;
	float _ground_own(real_t p_x, real_t p_z, real_t p_belt = 0.0) const;
	// Nesting (docs/ideas/steep-ranges.md, "Fix 4: a nested fine run"): a generator whose nest_parent is another one
	// with a result runs as the finer levels of that one's V-cycle over its own rect (edges held at the parent's
	// ground, the parent's rivers entering as inflows, a relaxation band nest_blend wide), and the parent's ground
	// reads it there (nest_list), blended over that band.
	NodePath nest_parent;
	real_t nest_blend = 0.0; // m; 0: two of the parent's cells
	real_t nest_w_world = 0.0; // the band in use (set by the parent)
	ObjectID nest_parent_id; // the parent this nest's result is read through
	LocalVector<TerrainGenerator3D *> nest_list; // on a parent: its nests with a result
	LocalVector<InflowPoint> nest_inflows;
	double result_scale = 1.0; // the relief scale of the last run (max_height)
	bool knob_limit = true; // knobs one cell wide lowered to what the grid holds at critical_slope
	int result_spikes_capped = 0; // hills one cell wide the last run lowered to what the grid can hold
	double result_strata_time = 0.0; // years the rock layers have risen by the end of the last run
	TerrainGenerator3D *_nest_parent_ready() const;
	void _nest_inflows(const TerrainGenerator3D *p_parent);
	void _nest_add(TerrainGenerator3D *p_nest);
	void _nest_remove(TerrainGenerator3D *p_nest);
	void _nest_detach_all();
	void _nest_notify(bool p_begin);
	void _nest_leave();
	void _nest_rebake();
	struct FillJob {
		const TerrainGenerator3D *gen;
		real_t x0;
		real_t z0;
		real_t spacing;
		int width;
		float *out; // width * rows, NaN outside
		bool far = false; // without on-demand droplet tiles' cut (a grid at twice their spacing or coarser)
	};
	static void _fill_row(void *p_job, uint32_t p_row);
	void _retire_globals();
	inline static ObjectID globals_owner; // the generator whose maps the terrain globals show
	HashSet<StringName> published_rects; // its rect globals, zeroed when it leaves the tree
	void _publish_globals();
	void _notification(int p_what);
	Vector3 _cell_position(int p_cell) const;
	Array _rivers(real_t p_min_area, bool p_cells, bool p_karst = false) const;
	PackedVector3Array _outfall_path(const Vector3 &p_mouth, const PackedVector3Array &p_river, int p_a, int p_b, const PackedFloat32Array &p_widths) const;
	Array _karst_rivers(const Array &p_raw) const; // the rivers with the karst's sinks and springs (WorldCaves)
	bool karst_rebuild_queued = false;
	void _on_karst_changed(const Rect2 &p_rect);
	void _karst_rebuild();
	void _bake_runoff(const LocalVector<uint8_t> &p_sea);
	float _runoff_sample(int p_field, real_t p_x, real_t p_z) const;
	float _flow(int p_cell, int p_month) const;
	void _fall_contract(Dictionary &r_fall, const PackedVector3Array &p_pts, int p_k, int p_e, const PackedInt32Array &p_cells, real_t p_width, real_t p_v0) const;
	void _route_runoff(const LocalVector<int32_t> &p_receivers, const LocalVector<int32_t> &p_order);
	void _alluvium_reach();
	double _crest_raw(int p_x, int p_z, double *r_rock = nullptr) const;
	double _crest_node(int p_x, int p_z, double *r_rock = nullptr) const;
	void _bake_crest_weight();
	void _bake_detail_keep();
	void _fill(real_t p_x0, real_t p_z0, real_t p_spacing, int p_width, int p_rows, float *r_out) const;

	// Holes (cave mouths): oriented boxes, the unit cube [-1, 1]^3 through `box`.
	struct Hole {
		Transform3D box;
		Transform3D inv;
		Rect2 rect; // plan bounds
	};
	LocalVector<Hole> holes;

protected:
	static void _bind_methods();

public:
	~TerrainGenerator3D();
	// The result as stages after the generator read it, for a cache key (world_cache.h): p_add(data, bytes) is called
	// for each piece in order. The result is a function of the stored properties (hashed by the caller) and the nodes
	// they point at; those nodes act through the ground, water and rivers, and runtime edits (touch-ups, holes) through
	// the ground and the hole list, so all of those go in too.
	template <typename F>
	void hash_result(const F &p_add) const {
		_hash_place(p_add);
		_hash_layers(p_add);
		// Nests: their ground is read through this one's.
		for (const TerrainGenerator3D *nest : nest_list) {
			const real_t w = nest->nest_w_world;
			p_add(&w, sizeof(w));
			nest->hash_result(p_add);
		}
	}
	// The same as a short name: the layers, some hundred MB in a large world (over a second), are gone through once after
	// each change (generate(), touch-ups, holes, a cleared result) and the name kept. For keys made while the world runs.
	// Any thread, outside a change (between the signals changing and generated).
	String get_result_key() const;

private:
	mutable Mutex result_key_mutex;
	mutable String result_key; // The layers' alone.
	mutable uint32_t result_key_for = 0; // The serial it was worked out at.
	SafeNumeric<uint32_t> result_serial{ 1 }; // Counts changes of the layers.
	void _result_changed() { result_serial.increment(); }

	template <typename F>
	void _hash_place(const F &p_add) const {
		const int32_t dims[] = { nx, ny, tile_lazy ? 1 : 0 }; // on-demand droplet tiles: far reads lack their cut
		p_add(dims, sizeof(dims));
		const Rect2 rr = get_result_rect();
		const double place[] = { double(rr.position.x), double(rr.position.y), double(rr.size.x), double(rr.size.y), double(cell_size) };
		p_add(place, sizeof(place));
	}
	template <typename F>
	void _hash_layers(const F &p_add) const {
		auto grid = [&](const auto &p_v) {
			const uint64_t n = p_v.size();
			p_add(&n, sizeof(n));
			p_add(p_v.ptr(), sizeof(p_v[0]) * n);
		};
		grid(heights);
		grid(heights_generated);
		grid(drainage);
		grid(sediment);
		grid(alluvium_reach);
		grid(soil);
		grid(rock);
		grid(talus);
		grid(scree_sorting);
		grid(beach);
		grid(coast_exposure);
		grid(hardness);
		grid(receivers);
		grid(channel_area);
		grid(water_body);
		grid(water_depth);
		grid(lake_rim);
		grid(lake_rim_weight);
		grid(scree_cover);
		grid(till_cover);
		grid(channel_of_cell);
		grid(glacial_ice);
		grid(touch_mask);
		grid(touch_flat);
		grid(tile_delta);
		grid(tile_flow);
		grid(tile_deposit);
		grid(dune_sand);
		grid(dune_plants);
		grid(dune_cover);
		grid(dune_water_table);
		grid(sea_sand);
		grid(sea_cover);
		for (const Channel &c : channels) {
			grid(c.points);
			grid(c.bed);
			grid(c.dep);
			grid(c.braid);
			grid(c.stage);
		}
		for (const FallLip &l : lips) {
			const real_t v[] = { l.origin.x, l.origin.y, l.top.x, l.top.y, l.run, l.h_top, l.h_bottom, l.half_width, real_t(l.notch ? 1 : 0) };
			p_add(v, sizeof(v));
		}
		for (const Hole &h : holes) {
			p_add(&h.box, sizeof(h.box));
		}
		// The sculpt layers' painted maps, finer than the grids (get_height reads them).
		for (const SculptFine &f : sculpt_fine) {
			const real_t v[] = { f.rect.position.x, f.rect.position.y, f.rect.size.x, f.rect.size.y, f.scale };
			p_add(v, sizeof(v));
			if (f.image.is_valid()) {
				const int32_t d[] = { f.image->get_width(), f.image->get_height(), int32_t(f.image->get_format()) };
				p_add(d, sizeof(d));
				const Vector<uint8_t> data = f.image->get_data();
				p_add(data.ptr(), data.size());
			}
		}
	}

public:
	void set_size(const Vector2 &p_size);
	Vector2 get_size() const { return size; }
	void set_cell_size(real_t p_size);
	real_t get_cell_size() const { return cell_size; }
	void set_seed(int p_seed) { seed = p_seed; }
	int get_seed() const { return seed; }

	void set_uplift(real_t p_value) { uplift = MAX(p_value, real_t(0.0)); }
	real_t get_uplift() const { return uplift; }
	void set_base_uplift(real_t p_value) { base_uplift = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_base_uplift() const { return base_uplift; }
	void set_uplift_map(const Ref<Texture2D> &p_map) { uplift_map = p_map; }
	Ref<Texture2D> get_uplift_map() const { return uplift_map; }
	void set_ranges(const TypedArray<NodePath> &p_ranges) { ranges = p_ranges; }
	TypedArray<NodePath> get_ranges() const { return ranges; }
	void set_range_width(real_t p_width) { range_width = MAX(p_width, real_t(1.0)); }
	real_t get_range_width() const { return range_width; }
	void set_uplift_noise(const Ref<Noise> &p_noise) { uplift_noise = p_noise; }
	Ref<Noise> get_uplift_noise() const { return uplift_noise; }
	void set_uplift_noise_strength(real_t p_value) { uplift_noise_strength = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_uplift_noise_strength() const { return uplift_noise_strength; }

	void set_erodibility(real_t p_value) { erodibility = MAX(p_value, real_t(0.0)); }
	real_t get_erodibility() const { return erodibility; }
	void set_area_exponent(real_t p_value) { area_exponent = CLAMP(p_value, real_t(0.1), real_t(1.0)); }
	real_t get_area_exponent() const { return area_exponent; }
	void set_hillslope_diffusion(real_t p_value) { hillslope_diffusion = MAX(p_value, real_t(0.0)); }
	real_t get_hillslope_diffusion() const { return hillslope_diffusion; }
	void set_deposition(real_t p_value) { deposition = MAX(p_value, real_t(0.0)); }
	real_t get_deposition() const { return deposition; }
	void set_critical_slope(real_t p_degrees) { critical_slope = CLAMP(p_degrees, real_t(0.0), real_t(80.0)); }
	real_t get_critical_slope() const { return critical_slope; }
	void set_flow_exponent(real_t p_value) { flow_exponent = CLAMP(p_value, real_t(0.0), real_t(10.0)); }
	real_t get_flow_exponent() const { return flow_exponent; }
	void set_time_step(real_t p_years) { time_step = MAX(p_years, real_t(1.0)); }
	real_t get_time_step() const { return time_step; }
	void set_steps(int p_steps) { steps = MAX(p_steps, 0); }
	int get_steps() const { return steps; }
	void set_coarse_levels(int p_levels) { coarse_levels = CLAMP(p_levels, -1, 8); }
	int get_coarse_levels() const { return coarse_levels; }
	void set_refine_steps(int p_steps) { refine_steps = MAX(p_steps, 0); }
	int get_refine_steps() const { return refine_steps; }
	int get_last_coarse_levels() const { return last_coarse_levels; }
	void set_initial_roughness(real_t p_value) { initial_roughness = MAX(p_value, real_t(0.0)); }
	real_t get_initial_roughness() const { return initial_roughness; }
	void set_outlet_edges(int p_edges) { outlet_edges = p_edges & 15; }
	int get_outlet_edges() const { return outlet_edges; }
	void set_sea_level(real_t p_value);
	real_t get_sea_level() const { return sea_level; }
	void set_height_offset(real_t p_value) { height_offset = p_value; }
	real_t get_height_offset() const { return height_offset; }
	void set_max_height(real_t p_value) { max_height = MAX(p_value, real_t(0.0)); }
	real_t get_max_height() const { return max_height; }
	void set_base_height_map(const String &p_path) { base_height_map = p_path; }
	String get_base_height_map() const { return base_height_map; }
	void set_base_height_range(const Vector2 &p_range) { base_height_range = p_range; }
	Vector2 get_base_height_range() const { return base_height_range; }
	String get_base_height_error() const { return last_base_height_error; }
	// The finest wavelength an imported map holds (two of its pixels or two grid cells, the coarser), m; 0 without one.
	real_t _import_band() const { return import_pixel > 0.0 ? 2.0 * MAX(import_pixel, result_cell) : 0.0; }

	void set_detail_enabled(bool p_enable) { detail_enabled = p_enable; }
	bool is_detail_enabled() const { return detail_enabled; }
	void set_detail_wavelength(real_t p_value) { detail_wavelength = MAX(p_value, real_t(1.0)); }
	real_t get_detail_wavelength() const { return detail_wavelength; }
	void set_detail_octaves(int p_value) { detail_octaves = CLAMP(p_value, 0, 12); }
	int get_detail_octaves() const { return detail_octaves; }
	void set_detail_depth(real_t p_value) { detail_depth = MAX(p_value, real_t(0.0)); }
	real_t get_detail_depth() const { return detail_depth; }
	void set_detail_reach(real_t p_value) { detail_reach = MAX(p_value, real_t(0.01)); }
	real_t get_detail_reach() const { return detail_reach; }
	void set_detail_gully_weight(real_t p_value) { detail_gully_weight = CLAMP(p_value, real_t(0.05), real_t(1.0)); }
	real_t get_detail_gully_weight() const { return detail_gully_weight; }
	void set_cliff_ledge_spacing(real_t p_value) { cliff_ledge_spacing = MAX(p_value, real_t(0.0)); }
	real_t get_cliff_ledge_spacing() const { return cliff_ledge_spacing; }
	void set_cliff_ledge_strength(real_t p_value) { cliff_ledge_strength = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_cliff_ledge_strength() const { return cliff_ledge_strength; }
	void set_cliff_ledge_armour(real_t p_value) { cliff_ledge_armour = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_cliff_ledge_armour() const { return cliff_ledge_armour; }
	void set_detail_crest(real_t p_value) { detail_crest = MAX(p_value, real_t(0.0)); }
	real_t get_detail_crest() const { return detail_crest; }
	void set_detail_assumed_slope(real_t p_value) { detail_assumed_slope = MAX(p_value, real_t(0.01)); }
	real_t get_detail_assumed_slope() const { return detail_assumed_slope; }

	// Tile erosion.
	void set_tile_erosion_enabled(bool p_enable) { tile_erosion_enabled = p_enable; }
	bool is_tile_erosion_enabled() const { return tile_erosion_enabled; }
	void set_tile_erosion_spacing(real_t p_value) { tile_erosion_spacing = MAX(p_value, real_t(0.25)); }
	real_t get_tile_erosion_spacing() const { return tile_erosion_spacing; }
	void set_tile_erosion_tile_size(real_t p_value) { tile_erosion_tile_size = MAX(p_value, real_t(16.0)); }
	real_t get_tile_erosion_tile_size() const { return tile_erosion_tile_size; }
	void set_tile_erosion_apron(real_t p_value) { tile_erosion_apron = MAX(p_value, real_t(0.0)); }
	real_t get_tile_erosion_apron() const { return tile_erosion_apron; }
	void set_tile_erosion_droplets(real_t p_value) { tile_erosion_droplets = MAX(p_value, real_t(0.0)); }
	real_t get_tile_erosion_droplets() const { return tile_erosion_droplets; }
	void set_tile_erosion_max_depth(real_t p_value) { tile_erosion_max_depth = MAX(p_value, real_t(0.1)); }
	void set_gully_incision(real_t p_value) { gully_incision = MAX(p_value, real_t(0.0)); }
	real_t get_gully_incision() const { return gully_incision; }
	real_t get_tile_erosion_max_depth() const { return tile_erosion_max_depth; }
	void set_tile_erosion_rock_hardness(real_t p_value) { tile_erosion_rock_hardness = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_tile_erosion_rock_hardness() const { return tile_erosion_rock_hardness; }

	// Geology and rivers.
	void set_soil_production(real_t p_value) { soil_production = MAX(p_value, real_t(1e-6)); }
	real_t get_soil_production() const { return soil_production; }
	void set_soil_depth_scale(real_t p_value) { soil_depth_scale = MAX(p_value, real_t(0.0)); }
	real_t get_soil_depth_scale() const { return soil_depth_scale; }
	void set_max_soil_depth(real_t p_value) { max_soil_depth = MAX(p_value, real_t(0.0)); }
	real_t get_max_soil_depth() const { return max_soil_depth; }
	void set_talus_angle(real_t p_value) { talus_angle = CLAMP(p_value, real_t(5.0), real_t(80.0)); }
	real_t get_talus_angle() const { return talus_angle; }
	void set_talus_reach(real_t p_value) { talus_reach = MAX(p_value, real_t(1.0)); }
	real_t get_talus_reach() const { return talus_reach; }
	// The sea build_water() made (null: none), for nodes that change its floor (RockField3D's coast forms).
	Node *get_sea_node() const { return ObjectDB::get_instance<Node>(sea_node); }
	void set_glacial_enabled(bool p_enable) { glacial_enabled = p_enable; }
	bool is_glacial_enabled() const { return glacial_enabled; }
	void set_glacial_ela(real_t p_value) { glacial_ela = p_value; }
	real_t get_glacial_ela() const { return glacial_ela; }
	void set_glacial_ela_from_climate(bool p_value) { glacial_ela_from_climate = p_value; }
	bool get_glacial_ela_from_climate() const { return glacial_ela_from_climate; }
	void set_glacial_ela_depression(real_t p_value) { glacial_ela_depression = p_value; }
	real_t get_glacial_ela_depression() const { return glacial_ela_depression; }
	// Today's equilibrium line from the climate_recipe (Ohmura, Kasser and Funk 1992), NAN without one.
	real_t get_climate_ela() const;
	// The ELA the ice ages use: glacial_ela, or from the climate (glacial_ela_from_climate).
	real_t get_glacial_ela_used() const;
	// The world cache's counters: loaded, stored, evicted (pieces since the start) and budget_mb (0 = no cap).
	static Dictionary get_world_cache_stats();
	void set_glacial_share(real_t p_value) { glacial_share = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_glacial_share() const { return glacial_share; }
	void set_glacial_final(real_t p_value) { glacial_final = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_final() const { return glacial_final; }
	void set_glacial_erosion(real_t p_value) { glacial_erosion = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_erosion() const { return glacial_erosion; }
	void set_glacial_rock_variation(real_t p_value) { glacial_rock_variation = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_rock_variation() const { return glacial_rock_variation; }
	void set_glacial_rock_scale(real_t p_value) { glacial_rock_scale = MAX(p_value, real_t(16.0)); }
	real_t get_glacial_rock_scale() const { return glacial_rock_scale; }
	void set_glacial_inflow_balance(real_t p_value) { glacial_inflow_balance = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_inflow_balance() const { return glacial_inflow_balance; }
	void set_glacial_coarse_cell(real_t p_value) { glacial_coarse_cell = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_coarse_cell() const { return glacial_coarse_cell; }
	void set_ice_worn_detail(bool p_enabled) { ice_worn_detail = p_enabled; }
	bool is_ice_worn_detail() const { return ice_worn_detail; }
	void set_glacial_sliding(real_t p_value) { glacial_sliding = MAX(p_value, real_t(0.0)); }
	real_t get_glacial_sliding() const { return glacial_sliding; }
	void set_glacial_converged(bool p_value) { glacial_converged = p_value; }
	bool is_glacial_converged() const { return glacial_converged; }
	real_t get_last_glacial_residual() const { return last_glacial_residual; }
	int get_last_glacial_steps() const { return last_glacial_outer; }
	real_t get_last_glacial_eroded() const { return last_glacial_eroded; }
	real_t get_last_glacial_ice_area() const { return last_glacial_ice_area; }
	real_t get_last_glacial_msec() const { return last_glacial_msec; }
	real_t get_glacier_depth(const Vector3 &p_global_position) const;
	void set_strata_enabled(bool p_enable) { strata_enabled = p_enable; }
	bool is_strata_enabled() const { return strata_enabled; }
	void set_strata_channel_area(real_t p_value) { strata_channel_area = MAX(p_value, real_t(0.0)); }
	real_t get_strata_channel_area() const { return strata_channel_area; }
	void set_strata_spacing(real_t p_value) { strata_spacing = MAX(p_value, real_t(1.0)); }
	real_t get_strata_spacing() const { return strata_spacing; }
	void set_strata_hard_fraction(real_t p_value) { strata_hard_fraction = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_strata_hard_fraction() const { return strata_hard_fraction; }
	void set_strata_hardness(real_t p_value) { strata_hardness = MAX(p_value, real_t(1.0)); }
	real_t get_strata_hardness() const { return strata_hardness; }
	void set_strata_cliff_angle(real_t p_value) { strata_cliff_angle = CLAMP(p_value, real_t(10.0), real_t(85.0)); }
	real_t get_strata_cliff_angle() const { return strata_cliff_angle; }
	void set_strata_dip(real_t p_value) { strata_dip = CLAMP(p_value, real_t(0.0), real_t(80.0)); }
	real_t get_strata_dip() const { return strata_dip; }
	void set_strata_dip_direction(real_t p_value) { strata_dip_direction = p_value; }
	real_t get_strata_dip_direction() const { return strata_dip_direction; }
	void set_strata_wobble(real_t p_value) { strata_wobble = MAX(p_value, real_t(0.0)); }
	real_t get_strata_wobble() const { return strata_wobble; }
	void set_river_runoff(real_t p_value);
	real_t get_river_runoff() const { return river_runoff; }
	void set_climate_recipe(const Ref<ClimateRecipe> &p_recipe) { climate_recipe = p_recipe; }
	Ref<ClimateRecipe> get_climate_recipe() const { return climate_recipe; }
	void set_river_month(int p_month);
	int get_river_month() const { return river_month; }
	bool has_runoff() const { return !flow_index.is_empty(); }
	double get_last_runoff_msec() const { return runoff_msec; }
	real_t get_mean_runoff() const { return real_t(runoff_mean); }
	real_t get_runoff_at(const Vector3 &p_global_position, int p_month = -1) const;
	real_t get_snow_water_at(const Vector3 &p_global_position, int p_month) const;
	real_t get_discharge_at(const Vector3 &p_global_position, int p_month = -1) const;
	void set_river_width_coefficient(real_t p_value) { river_width_coefficient = MAX(p_value, real_t(0.0)); }
	real_t get_river_width_coefficient() const { return river_width_coefficient; }
	void set_publish_shader_globals(bool p_enable) { publish_shader_globals = p_enable; }
	bool is_publishing_shader_globals() const { return publish_shader_globals; }

	// Coast and lakes.
	void set_ocean_edges(int p_edges) { ocean_edges = p_edges & 15; }
	int get_ocean_edges() const { return ocean_edges; }
	void set_coast_distance(real_t p_value) { coast_distance = MAX(p_value, real_t(0.0)); }
	real_t get_coast_distance() const { return coast_distance; }
	void set_coast_roughness(real_t p_value) { coast_roughness = MAX(p_value, real_t(0.0)); }
	real_t get_coast_roughness() const { return coast_roughness; }
	void set_coast_wavelength(real_t p_value) { coast_wavelength = MAX(p_value, real_t(10.0)); }
	real_t get_coast_wavelength() const { return coast_wavelength; }
	void set_sea_map(const Ref<Texture2D> &p_map) { sea_map = p_map; }
	Ref<Texture2D> get_sea_map() const { return sea_map; }
	void set_seabed_profile(real_t p_value) { seabed_profile = MAX(p_value, real_t(0.0)); }
	real_t get_seabed_profile() const { return seabed_profile; }
	void set_shelf_slope(real_t p_value) { shelf_slope = MAX(p_value, real_t(0.0)); }
	real_t get_shelf_slope() const { return shelf_slope; }
	void set_max_sea_depth(real_t p_value) { max_sea_depth = MAX(p_value, real_t(0.1)); }
	real_t get_max_sea_depth() const { return max_sea_depth; }
	void set_plunging_cliffs(bool p_value) { plunging_cliffs = p_value; }
	bool is_plunging_cliffs() const { return plunging_cliffs; }
	void set_beach_width(real_t p_value) { beach_width = MAX(p_value, real_t(0.0)); }
	real_t get_beach_width() const { return beach_width; }
	void set_beach_slope(real_t p_value) { beach_slope = CLAMP(p_value, real_t(0.001), real_t(1.0)); }
	real_t get_beach_slope() const { return beach_slope; }
	void set_dunes_enabled(bool p_value) { dunes_enabled = p_value; }
	bool is_dunes_enabled() const { return dunes_enabled; }
	void set_dune_belt_width(real_t p_value) { dune_belt_width = MAX(p_value, real_t(0.0)); }
	real_t get_dune_belt_width() const { return dune_belt_width; }
	void set_dune_cell(real_t p_value) { dune_cell = CLAMP(p_value, real_t(0.5), real_t(16.0)); }
	real_t get_dune_cell() const { return dune_cell; }
	void set_dune_supply(real_t p_value) { dune_supply = MAX(p_value, real_t(0.0)); }
	real_t get_dune_supply() const { return dune_supply; }
	void set_dune_steps(int p_value) { dune_steps = MAX(p_value, 0); }
	int get_dune_steps() const { return dune_steps; }
	void set_dune_wind_angle(real_t p_value) { dune_wind_angle = p_value; }
	real_t get_dune_wind_angle() const { return dune_wind_angle; }
	void set_dune_vegetation(real_t p_value) { dune_vegetation = CLAMP(p_value, real_t(0.0), real_t(1.0)); }
	real_t get_dune_vegetation() const { return dune_vegetation; }
	real_t get_dune_height(const Vector3 &p_global_position) const { return _dune_sample(dune_sand, p_global_position.x, p_global_position.z); }
	real_t get_dune_stability(const Vector3 &p_global_position) const { return _dune_sample(dune_plants, p_global_position.x, p_global_position.z); }
	void set_dune_slacks(bool p_value) { dune_slacks = p_value; }
	bool is_dune_slacks() const { return dune_slacks; }
	real_t get_water_table_depth_at(const Vector3 &p_global_position) const;
	real_t get_beach_at(const Vector3 &p_global_position) const;
	real_t get_coast_exposure_at(const Vector3 &p_global_position) const;
	Rect2 get_dune_rect() const;
	real_t get_last_dune_msec() const { return last_dune_msec; }
	real_t get_last_dune_volume() const { return last_dune_volume; }
	real_t get_last_dune_max() const { return last_dune_max; }
	void set_sand_seas_enabled(bool p_value) { sand_seas_enabled = p_value; }
	bool is_sand_seas_enabled() const { return sand_seas_enabled; }
	void set_sand_sea_rect(const Rect2 &p_rect) { sand_sea_rect = p_rect.abs(); }
	Rect2 get_sand_sea_rect() const { return sand_sea_rect; }
	void set_sand_sea_kind(SandSeaKind p_kind) { sand_sea_kind = p_kind; }
	SandSeaKind get_sand_sea_kind() const { return sand_sea_kind; }
	void set_sand_sea_depth(real_t p_value) { sand_sea_depth = MAX(p_value, real_t(0.0)); }
	real_t get_sand_sea_depth() const { return sand_sea_depth; }
	void set_sand_sea_wind_angle(real_t p_value) { sand_sea_wind_angle = p_value; }
	real_t get_sand_sea_wind_angle() const { return sand_sea_wind_angle; }
	void set_sand_sea_scale(real_t p_value) { sand_sea_scale = CLAMP(p_value, real_t(0.5), real_t(64.0)); }
	real_t get_sand_sea_scale() const { return sand_sea_scale; }
	void set_sand_sea_steps(int p_value) { sand_sea_steps = MAX(p_value, 0); }
	int get_sand_sea_steps() const { return sand_sea_steps; }
	void set_sand_sea_edge(real_t p_value) { sand_sea_edge = MAX(p_value, real_t(0.0)); }
	real_t get_sand_sea_edge() const { return sand_sea_edge; }
	real_t get_sand_sea_height(const Vector3 &p_global_position) const { return _sea_sample(p_global_position.x, p_global_position.z); }
	real_t get_sand_depth_at(const Vector3 &p_global_position) const;
	real_t get_sand_interdune_at(const Vector3 &p_global_position) const;
	// The dune-building wind (unit, x and z) the sand sea was grown under: granule ripples' crests run across it.
	Vector2 get_sand_wind_direction() const { return Vector2(TerrainDMath::cos(Math::deg_to_rad(sand_sea_wind_angle)), TerrainDMath::sin(Math::deg_to_rad(sand_sea_wind_angle))); }
	void set_sand_sea_compound(bool p_value) { sand_sea_compound = p_value; }
	bool is_sand_sea_compound() const { return sand_sea_compound; }
	void set_sand_sea_mask(const Ref<Image> &p_mask) { sand_sea_mask = p_mask; }
	Ref<Image> get_sand_sea_mask() const { return sand_sea_mask; }
	void set_nebkha_density(real_t p_value) { nebkha_density = MAX(p_value, real_t(0.0)); }
	real_t get_nebkha_density() const { return nebkha_density; }
	real_t get_nebkha_height(const Vector3 &p_global_position) const { return _nebkha_sample(p_global_position.x, p_global_position.z); }
	void set_solifluction_lobes(real_t p_value) { solifluction_lobes = MAX(p_value, real_t(0.0)); }
	real_t get_solifluction_lobes() const { return solifluction_lobes; }
	Vector3 get_solifluction_at(const Vector3 &p_global_position) const { return _lobe_sample(p_global_position.x, p_global_position.z); }
	int get_solifluction_lobe_count() const { return int(lobes.size()); }
	PackedVector4Array get_nebkhas(const Rect2 &p_rect) const;
	void set_oasis_count(int p_value) { oasis_count = CLAMP(p_value, 0, 64); }
	int get_oasis_count() const { return oasis_count; }
	void set_oasis_springs(const NodePath &p_path) { oasis_springs = p_path; }
	NodePath get_oasis_springs() const { return oasis_springs; }
	PackedVector4Array get_springs() const;
	bool carve_oases();
	real_t get_last_sand_sea_msec() const { return last_sand_sea_msec; }
	real_t get_last_sand_sea_max() const { return last_sand_sea_max; }
	void set_lake_count(int p_count) { lake_count = CLAMP(p_count, 0, 256); }
	int get_lake_count() const { return lake_count; }
	void set_gorge_age(double p_years) { gorge_age = MAX(p_years, 0.0); }
	double get_gorge_age() const { return gorge_age; }
	void set_moraine_age(double p_years) { moraine_age = MAX(p_years, 0.0); }
	double get_moraine_age() const { return moraine_age; }
	double get_last_moraine_volume() const { return last_moraine_volume; }
	void set_scree_age(double p_years) { scree_age = MAX(p_years, 0.0); }
	double get_scree_age() const { return scree_age; }
	double get_last_scree_volume() const { return last_scree_volume; }
	void set_meander_age(double p_years) { meander_age = MAX(p_years, 0.0); }
	double get_meander_age() const { return meander_age; }
	int get_last_meander_count() const { return last_meander_count; }
	int get_last_oxbow_count() const { return last_oxbow_count; }
	void set_outwash_age(double p_years) { outwash_age = MAX(p_years, 0.0); }
	double get_outwash_age() const { return outwash_age; }
	int get_last_braid_count() const { return last_braid_count; }
	Array get_braidplains() const;
	void set_gorge_rate(double p_rate) { gorge_rate = MAX(p_rate, 0.0); }
	double get_gorge_rate() const { return gorge_rate; }
	void set_fan_backfill(bool p_enable) { fan_backfill = p_enable; }
	bool get_fan_backfill() const { return fan_backfill; }
	int get_last_slots_filled() const { return last_slots_filled; }
	void set_plunge_pools(bool p_enable) { plunge_pools = p_enable; }
	bool get_plunge_pools() const { return plunge_pools; }
	void set_fall_lips(bool p_enable) { fall_lips = p_enable; }
	bool get_fall_lips() const { return fall_lips; }
	void set_inflows(const TypedArray<NodePath> &p_inflows) { inflows = p_inflows; }
	TypedArray<NodePath> get_inflows() const { return inflows; }
	void set_inflow_area(real_t p_km2) { inflow_area = MAX(p_km2, real_t(0.0)); }
	real_t get_inflow_area() const { return inflow_area; }
	Array get_inflow_cells() const;
	void set_lakes(const TypedArray<NodePath> &p_lakes) { lakes = p_lakes; }
	TypedArray<NodePath> get_lakes() const { return lakes; }
	void set_lake_depth(real_t p_value) { lake_depth = MAX(p_value, real_t(1.0)); }
	real_t get_lake_depth() const { return lake_depth; }
	void set_lake_catchment(real_t p_value) { lake_catchment = MAX(p_value, real_t(0.0)); }
	real_t get_lake_catchment() const { return lake_catchment; }
	void set_lake_min_area(real_t p_value) { lake_min_area = MAX(p_value, real_t(0.0)); }
	real_t get_lake_min_area() const { return lake_min_area; }
	void set_lake_spacing(real_t p_value) { lake_spacing = MAX(p_value, real_t(0.0)); }
	real_t get_lake_spacing() const { return lake_spacing; }
	void set_lake_evaporation(real_t p_value) { lake_evaporation = MAX(p_value, real_t(0.0)); }
	real_t get_lake_evaporation() const { return lake_evaporation; }

	void set_terrain(const NodePath &p_path) { terrain_path = p_path; }
	NodePath get_terrain() const { return terrain_path; }
	void set_deformer(const NodePath &p_path) { deformer_path = p_path; }
	NodePath get_deformer() const { return deformer_path; }
	void set_ground_mesh(const NodePath &p_path) { ground_mesh_path = p_path; }
	NodePath get_ground_mesh() const { return ground_mesh_path; }

	// World XZ rectangle the generator covers (centred on the node), position.x = X, position.y = Z.
	Rect2 get_world_rect() const;
	// Where the last generate() ran: the rect the result's heights cover. Safe from worker threads (the node's
	// global transform is not); get_world_rect() before the first generate().
	Rect2 get_result_rect() const { return result_rect.has_area() ? result_rect : get_world_rect(); }
	// Cliff ledge lips (the contract in docs/ideas/terrain-generation.md, "Ledge lips"): the outer edges of the
	// benches cliff_ledge_spacing steps into faces, where a hard bed caps the riser below it. Read-only and safe from
	// worker threads (as get_height). Points along each lip about p_step metres apart inside p_rect (world xz).
	struct LedgeLip {
		Vector3 position; // on the drawn heightfield at the lip's edge (world, m)
		Vector3 out; // horizontal unit vector out of the face (downhill), the way a slab overhangs
		Vector3 face_normal; // unit normal of the riser under the lip (the face a slab overhangs)
		float bed_thickness = 0.0f; // m: height of the bed under the lip (the riser down to the bench below)
		float cap_thickness = 0.0f; // m: the hard cap's thickness at the lip (a slab's)
		float overhang = 0.0f; // m: how far the cap may stand out past the riser (cantilever limit times hardness)
		float hardness = 0.0f; // 0..1: the bed's hardness (0 weathers back flush, no slab)
		float weight = 0.0f; // 0..1: the ledges' share there (steepness, water and scree fades)
	};
	void get_ledge_lips(const Rect2 &p_rect, real_t p_step, LocalVector<LedgeLip> &r_lips) const;
	TypedArray<Dictionary> get_ledge_lips_bind(const Rect2 &p_rect, real_t p_step) const;
	Vector2i get_grid_size() const { return Vector2i(nx, ny); }

	// Runs the simulation. Returns false when nothing could run (empty size).
	bool generate();
	// Writes the result into the terrain. Returns the number of vertices written.
	int write_to_terrain();
	// generate() then write_to_terrain(); the inspector's Generate button.
	int bake();
	bool has_result() const { return nx > 0; }
	mutable bool warned_no_result = false; // get_height() from a script before a result: one error, not one a call
	real_t _get_height_bind(const Vector3 &p_global_position) const;
	void clear_result();

	// Generated ground (bicubic between grid nodes, plus height_offset, plus the detail filter); NaN outside or
	// before generate().
	real_t get_height(const Vector3 &p_global_position) const;
	float base_height_at(const Vector2 &p_xz) const; // the ground under a river (PhysXRiver3D.base_height_source)
	// Holes: where the ground is open (a cave mouth's passage). The heights stay as they are; is_hole() says
	// whether the ground at a point's x, z lies inside a hole, and Landscape3D leaves those samples out of its mesh
	// and collision. p_box maps the unit cube [-1, 1]^3 onto the hole. Holes go when the terrain is generated again.
	bool add_hole(const Transform3D &p_box);
	void clear_holes();
	bool is_hole(const Vector3 &p_global_position) const;
	bool is_hole_span(real_t p_x, real_t p_z, real_t p_y0, real_t p_y1) const;
	bool has_holes_in(const Rect2 &p_rect) const;
	int get_hole_count() const { return int(holes.size()); }
	TypedArray<Transform3D> get_holes() const;
	// The simulated ground without the detail filter.
	real_t get_base_height(const Vector3 &p_global_position) const;
	real_t get_drainage_area(const Vector3 &p_global_position) const;
	real_t get_sediment_depth(const Vector3 &p_global_position) const;
	Ref<Image> get_height_image() const;
	Ref<Image> sample_heights(const Vector2 &p_origin, real_t p_spacing, const Vector2i &p_size) const;
	Ref<Image> get_drainage_image() const;
	Ref<Image> get_sediment_image() const;
	Ref<Image> get_uplift_image() const;

	// Tile erosion.
	real_t get_tile_flow(const Vector3 &p_global_position) const;
	// (channel floor 0..1, deposit m) as the shaders' terrain_gully(): the slope-area rule on the droplets' flow.
	Vector2 get_gully_at(const Vector3 &p_global_position, real_t p_normal_y) const;
	real_t get_tile_deposit(const Vector3 &p_global_position) const;
	double get_last_tile_erosion_msec() const { return last_tile_erosion_msec; }
	bool is_tile_erosion_lazy() const { return tile_lazy; }
	void set_tile_erosion_on_demand_side(int p_nodes) { tile_erosion_on_demand_side = MAX(p_nodes, 2); }
	int get_tile_erosion_on_demand_side() const { return tile_erosion_on_demand_side; }
	// Reads made inside one (on this thread) see the ground without the on-demand droplet tiles' cut: for
	// whole-world grids far coarser than the tiles (a Landscape3D's 4 m grid), which would otherwise erode every tile.
	static thread_local int far_reads;
	struct FarRead {
		bool on = true;
		explicit FarRead(bool p_on = true) :
				on(p_on) {
			far_reads += on ? 1 : 0;
		}
		~FarRead() { far_reads -= on ? 1 : 0; }
	};
	// The same for scripts reading a whole world coarsely (on the calling thread, until end_far_reads).
	void begin_far_reads() const { far_reads++; }
	void end_far_reads() const { far_reads = MAX(far_reads - 1, 0); }

	// Geology (soil, rock, talus) and rivers.
	real_t get_soil_depth(const Vector3 &p_global_position) const;
	real_t get_rock_exposure(const Vector3 &p_global_position) const;
	real_t get_talus(const Vector3 &p_global_position) const;
	real_t get_scree_sorting(const Vector3 &p_global_position) const;
	real_t get_rock_hardness(const Vector3 &p_global_position) const;
	Array get_river_sites(real_t p_min_area = 1.0e5, real_t p_min_discharge = 0.0, real_t p_run = 200.0) const;
	Array get_waterfalls(real_t p_min_area = 1.0e5, real_t p_min_height = 5.0) const;
	// Contact springs where each hard band's base crops out (spring_lines): position, direction, band, discharge (in
	// river_month), discharge_months, mean (m3/s), recharge_area (m2). Mean flow of at least p_min_discharge.
	Array get_contact_springs(real_t p_min_discharge = 0.0) const;
	void set_spring_lines(bool p_enable);
	bool get_spring_lines() const { return spring_lines; }
	void set_spring_infiltration(real_t p_value);
	real_t get_spring_infiltration() const { return spring_infiltration; }
	void set_spring_recession(real_t p_days);
	real_t get_spring_recession() const { return spring_recession; }
	void set_spring_min_discharge(real_t p_value);
	real_t get_spring_min_discharge() const { return spring_min_discharge; }
	PackedVector4Array get_boulders(const Rect2 &p_rect, real_t p_density = 1.0) const;
	void set_spray_cell(real_t p_cell) { spray_cell = MAX(p_cell, real_t(0.0)); }
	real_t get_spray_cell() const { return spray_cell; }
	real_t get_spray_potential(const Vector3 &p_global_position) const;
	Ref<Image> get_spray_image() const;
	void set_spray_window(bool p_enable);
	bool get_spray_window() const { return spray_window; }
	Rect2 get_spray_window_rect() const;
	int get_spray_blocks() const;
	bool update_spray_focus(const Vector3 &p_focus);
	void set_nest_parent(const NodePath &p_path);
	NodePath get_nest_parent() const { return nest_parent; }
	void set_nest_blend(real_t p_metres) { nest_blend = MAX(p_metres, real_t(0.0)); }
	real_t get_nest_blend() const { return nest_blend; }
	int get_nest_count() const;
	bool is_nested() const;
	real_t get_relief_scale() const { return real_t(result_scale); }
	void set_sky_occlusion(bool p_enable);
	bool is_sky_occlusion_enabled() const { return sky_occlusion; }
	void set_sky_cell(real_t p_cell) { sky_cell = MAX(p_cell, real_t(1.0)); }
	real_t get_sky_cell() const { return sky_cell; }
	void set_sky_distance(real_t p_distance) { sky_distance = MAX(p_distance, real_t(0.0)); }
	real_t get_sky_distance() const { return sky_distance; }
	real_t get_sky_visibility(const Vector3 &p_global_position) const;
	Ref<Image> get_sky_image(int p_layer = 0) const;
	void set_sky_far_cell(real_t p_cell) { sky_far_cell = MAX(p_cell, real_t(1.0)); }
	real_t get_sky_far_cell() const { return sky_far_cell; }
	// The window of fine sky occlusion follows this point (world); the camera's when it is not called. p_wait:
	// return once the window round it is built. True when the window is in use (a large world).
	bool update_sky_focus(const Vector3 &p_focus, bool p_wait = false);
	bool is_sky_window_used() const { return sky_near; }
	Rect2 get_sky_window_rect() const { return _sky_near_rect(); }
	real_t get_sky_grid_cell() const { return sky_grid_cell; }
	double get_last_sky_msec() const { return last_sky_msec; }
	double get_last_sky_light_msec() const { return last_sky_light_msec; }
	bool update_sky_light(const Ref<Image> &p_panorama);
	void set_guide_preview(bool p_enable) { guide_preview = p_enable; }
	bool is_guide_preview() const { return guide_preview; }
	void set_guide_preview_scale(real_t p_scale) { guide_preview_scale = CLAMP(p_scale, real_t(1.0), real_t(16.0)); }
	real_t get_guide_preview_scale() const { return guide_preview_scale; }
	// A guide under this generator changed: with guide_preview, run preview() once it has been still for 0.4 s.
	void guide_changed();
	// generate() and write_to_terrain() at guide_preview_scale times the cell size; the cell size is restored after.
	int preview();
	double get_last_preview_msec() const { return last_preview_msec; }
	// Apply the TerrainBrush3D touch-ups under this generator to the generated ground and re-solve the lakes and
	// rivers (generate() does this itself). False with no generated ground.
	bool apply_touch_ups();
	// A brush under this generator changed: apply_touch_ups() and write_to_terrain() once it has been still for 0.4 s.
	void touch_up_changed(const Rect2 &p_area = Rect2());
	bool is_touching_up() const { return touching_up; }
	Rect2 get_last_touch_up_rect() const { return last_touch_rect; }
	int get_last_touch_up_cells() const { return last_touch_cells; }
	int get_last_touch_up_lakes() const { return last_touch_lakes; }
	double get_last_touch_up_msec() const { return last_touch_msec; }
	Dictionary get_last_touch_up_stages() const { return touch_stages; }
	void set_sun_shadows(bool p_enable);
	bool is_sun_shadows() const { return sun_shadows; }
	void set_sun_shadow_window(bool p_enable);
	bool is_sun_shadow_window() const { return sun_shadow_window; }
	bool update_sun_focus(const Vector3 &p_focus, bool p_wait = false);
	void set_sun_light(const NodePath &p_path);
	NodePath get_sun_light() const { return sun_light; }
	bool update_sun_horizon(const Vector3 &p_to_sun);
	Ref<Image> get_sun_horizon_image() const;
	real_t get_last_sun_horizon_msec() const { return last_sun_horizon_msec; }
	void set_sky_light_source(const NodePath &p_path);
	NodePath get_sky_light_source() const { return sky_light_source; }
	void set_sky_light_interval(real_t p_seconds) { sky_light_interval = MAX(p_seconds, real_t(0.0)); }
	real_t get_sky_light_interval() const { return sky_light_interval; }
	Color get_geology_at(const Vector3 &p_global_position) const;
	// get_geology_image()'s channels at a point (sand as a negative soil depth, till as a negative talus), the map
	// the materials lay their layers by; NaN in r outside the result.
	// The dunes' loose sand share 0..1 at a point on the dune grid's own spacing (full at 20 cm); 0 off the dunes.
	float get_dune_cover_at(real_t p_x, real_t p_z) const;
	Color get_material_geology_at(const Vector3 &p_global_position) const;
	Ref<Image> get_geology_image() const;
	Ref<Texture2D> get_geology_texture() const { return geology_texture; }
	static String get_geology_shader_code();
	static String get_sand_shader_code();
	String get_detail_shader_code() const;
	real_t get_discharge(real_t p_area) const;
	Array get_rivers(real_t p_min_area, bool p_karst = true) const;
	Array build_river_paths(Node *p_parent, real_t p_min_area);

	// Coast and lakes.
	bool has_sea_result() const { return has_sea; }
	// Time the coast, lakes and their routing took in the last generate() (part of get_last_generate_msec()).
	double get_last_water_msec() const { return last_water_msec; }
	int get_lake_result_count() const { return int(lake_info.size()); }
	Array get_lake_results() const;
	real_t get_water_level(const Vector3 &p_global_position) const;
	real_t get_water_depth(const Vector3 &p_global_position) const;
	Ref<Image> get_water_image() const;
	Array build_water(Node *p_parent);

	double get_last_generate_msec() const { return last_generate_msec; }
	double get_last_write_msec() const { return last_write_msec; }
	int get_last_steps() const { return last_steps; }
	int64_t get_last_deposition_passes() const { return last_deposition_passes; }
	real_t get_last_change() const { return last_change; }
	int get_last_spikes_capped() const { return result_spikes_capped; }
	void set_knob_limit(bool p_enable) { knob_limit = p_enable; }
	bool get_knob_limit() const { return knob_limit; }

	Callable get_bake_button();
	void set_generate_on_ready(bool p_enable);
	bool is_generate_on_ready() const { return generate_on_ready; }
	void set_cache_stages(bool p_enable) { cache_stages = p_enable; }
	bool is_caching_stages() const { return cache_stages; }
	void set_water_on_ready(bool p_enable);
	bool is_water_on_ready() const { return water_on_ready; }
	void set_water_river_min_area(real_t p_area) { water_river_min_area = MAX(real_t(0.0), p_area); }
	real_t get_water_river_min_area() const { return water_river_min_area; }

	PackedStringArray get_configuration_warnings() const override;
};

VARIANT_ENUM_CAST(TerrainGenerator3D::OutletEdge);
VARIANT_ENUM_CAST(TerrainGenerator3D::SandSeaKind);
