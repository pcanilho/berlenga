/**************************************************************************/
/*  vegetation_field_3d.h                                                 */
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

#include "contact_trample.h"
#include "desert_springs.h"
#include "grass_field_3d.h"
#include "plant_species.h"
#include "vegetation_holes.h"
#include "vegetation_obstacles.h"
#include "vegetation_paths.h"
#include "vegetation_sward.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/condition_variable.h"
#include "core/os/rw_lock.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

#include "modules/world/streaming_source_3d.h"
#include "modules/world/world_exclusion_3d.h"

class MultiMesh;
class MultiMeshInstance3D;
class PlantSpecies;
class Mesh;
class Image;
class TerrainDataMap3D;

// Places a Biome over a TerrainDataMap3D, Horizon-style (docs/ideas/vegetation-placement.md):
// per tile, species in priority order, a tiled Poisson-disk pattern (Bridson 2007) dithered
// by rank against density x rules, each plant keeping later species out of its footprint.
// One MultiMeshInstance3D per species mesh per tile. Deterministic for a seed.
class VegetationField3D : public Node3D, public WorldPlantColorProvider {
	GDCLASS(VegetationField3D, Node3D);

	// Plants bend under bodies where no GrassField3D keeps the trample field (docs/ideas/world-links.md).
	ContactTrample contact_trample;
	static VegetationField3D *contact_trample_owner;
	void _contact_trample_step(double p_delta);
	// Motion bounds for cached sun shadows (vegetation_motion_bound.h): each swaying plant cell declares how far the
	// wind can move its plants, from PlantGenerator::get_bend_bounds() at the weather's strongest wind.
	double motion_bound_clock = 0.0;
	float motion_bound_speed = -1.0f; // the speed the cached offsets hold for (stepped up to powers of 1.1)
	float motion_bound_response = 1.0f; // and the wind response (VegetationMotionBound::wind_response())
	HashMap<ObjectID, float> motion_offsets; // mesh -> get_bend_bounds() offset at motion_bound_speed
	LocalVector<ObjectID> motion_bound_cells; // New, or with another scale: bounded in the next step.
	bool motion_bound_all = false; // Every cell again, at once: the cells' meshes changed.
	LocalVector<ObjectID> motion_bound_sweep; // Every cell again, some a step: the wind's bound changed.
	void _motion_bound_step(double p_delta);
	void _motion_bound_cell(MultiMeshInstance3D *p_cell);
	void _add_cell(MultiMeshInstance3D *p_cell);

public:
	// WorldPlantColorProvider: the placed plants over the ground, from the far map (their colour and cover).
	Color contract_plant_albedo_at(const Vector3 &p_position) const override;

	Vector2 get_contact_trample_at(const Vector3 &p_position) const { return contact_trample.get_at(p_position); }

private:

	struct Pattern {
		LocalVector<Vector2> points; // In [0, tile_size).
		LocalVector<float> ranks; // In [0, 1), a random permutation.
		LocalVector<float> randoms; // Per point, for yaw, scale and variant.
	};

	struct Placed {
		Vector2 xz;
		float footprint = 0.0f;
		int species = 0;
		bool deadwood = false; // A log: plants on and beside it ignore its footprint.
		bool top = false; // On a stone's top: plants on the ground round the stone and on its top do not crowd each other.
		bool known = false; // A surveyed plant (plant_survey): its own species' pattern keeps off it too.
	};
	// A placed log (a species marked "deadwood" whose meshes carry tree_deadwood_axis), in world space.
	struct Deadwood {
		Vector3 a, b;
		float radius = 0.0f;
		bool stone = false; // With pit: a stone a tree's roots grow over (tree_root_stone), kept clear like a pit, not counted as wood.
		bool pit = false; // An uprooted tree's root pit (mesh meta tree_root_pit): a disc of bare soil of this radius round a, not wood.
		int8_t feature = -1; // A place on a log's surface (tree_deadwood_features: 0 peel edge, 1 drying check): a the point, b - a its outward normal (1 cm); not wood.
	};
	// The log nearest a point, as seen from above.
	struct DeadwoodHit {
		float side = 1e9f; // Metres from the log's side across the ground; negative under it.
		float radius = 0.0f;
		float top = 0.0f; // Height of the log's upper surface over the point (under it).
		float axis_y = 0.0f; // Height of the log's axis at the nearest point along it.
		Vector3 normal = Vector3(0, 1, 0); // The surface's normal there.
		Vector2 across; // Unit direction from the axis to the point, across the ground.
	};
	static constexpr float DEADWOOD_CELL = 4.0f;
	static constexpr float DEADWOOD_BESIDE_GAP = 0.15f; // Plants beside a log only where its underside is within this of the ground.
	static constexpr float WOOD_FEEDER_HEIGHT = 0.2f; // How far up a log's side a wood feeder roots (at most its axis).
	static constexpr float WOOD_FEEDER_LEAN_DEG = 15.0f; // How far a wood feeder tips out of the bark.
	static constexpr float WOOD_FEEDER_REACH = 0.6f; // How far along a log a wood feeder looks for a crack or bark edge to root in.
	static constexpr float WOOD_FEEDER_INSET = 0.015f; // How far a wood feeder's foot sits into the log's side (its moss and bark).
	static constexpr float DEADWOOD_MOSS_LIFT = 0.022f; // Plants on a log stand on its moss (the trees' shell, 1.1 to 2.5 cm proud of the bark).
	static constexpr float DUNE_SAND_MIN = 0.3f; // Metres of dune sand (TerrainGenerator3D.get_dune_height()) that count as a dune for RULE_DUNE.
	static constexpr float ROOT_STONE_MARGIN = 0.04f; // Floor plants keep this far off a stone a tree's roots grow over.
	LocalVector<Deadwood> deadwood;
	HashMap<Vector2i, LocalVector<int>> deadwood_grid;
	float deadwood_max_radius = 0.0f;
	// The nearest log within reach of its side, this field's own (under crown_lock).
	bool _deadwood_at(const Vector2 &p_xz, float p_reach, DeadwoodHit &r_hit, float p_min_radius = 0.0f) const;
	// The nearest crack or bark edge on a log's side (tree_deadwood_features) to a point, within reach
	// across the ground, between p_low and p_high over the ground there; p_any: whether the logs there
	// carry features at all.
	bool _deadwood_feature_at(const Vector3 &p_pos, float p_reach, float p_low, float p_high, float p_ground, Vector3 &r_point, Vector3 &r_normal, bool &r_any) const;
	// Whether the point lies in a placed root pit, this field's own (under crown_lock).
	bool _pit_at(const Vector2 &p_xz) const;
	// A placed crown that shades the ground under it.
	struct Crown {
		Vector2 xz;
		float radius = 0.0f;
		float opacity = 0.0f;
		float top = 0.0f; // Crown top above the ground, metres.
		float conifer = 0.0f; // 1 for a needle-leaved crown.
		float stem = 0.0f; // The stem's foot at the soil line (flare and root ridges), metres from its centre.
		float base = 0.0f; // Crown base above the ground (its lowest foliage), metres.
		int species = -1; // Index into the biome's species (get_crowns_near()).
		float scale = 1.0f; // The instance's scale.
		float y = 0.0f; // The ground under it, world y.
	};
	NodePath weather_map; // A WeatherMap3D that gets the placed canopy as its canopy_map.
	NodePath spring_pools; // An OasisSprings3D: its pools' outlines for PlantSpecies.RULE_POOL_DISTANCE.
	Vector2 litter_wind; // Downwind lean of the leaf drift; zero: from the weather map's wind.
	Vector2 litter_skew; // The lean of the last placement.
	NodePath canopy_field; // Another VegetationField3D whose crowns also shade this one's plants.
	// Painted or generated density over a world rect: each species reads one channel (PlantSpecies.mask_channel).
	Ref<Texture2D> density_mask;
	Rect2 density_mask_rect;
	Ref<Resource> plant_survey; // a PlantSurvey: known plants (docs/ideas/survey-terrain.md, item 2)
	// Biome map (docs/ideas/editor-tools.md, D; Unreal PCG Biome Core's texture biomes): fields that share one painted
	// map each take one channel, its share of the channels painted there (normalised when they sum past 1); outside
	// the map's rect the field grows everywhere.
	Ref<Texture2D> biome_map;
	Rect2 biome_map_rect;
	int biome_channel = -1;
	PackedVector4Array obstacles;
	VegetationObstacles obstacle_grid; // obstacles, and the rock_field's stones fetched so far (its rocks, set under rock_lock).
	// A RockField3D whose stones the plants keep out of, fetched round each tile as it is placed (get_obstacles), in
	// place of (or as well as) the obstacles array: no world-wide list of every stone.
	NodePath rock_field;
	// Drylands (WorldContracts::bare_patch): no cover plants on the climate's bare soil patches, which the terrain
	// material and GrassField3D draw from the same pattern. Read when a tile is placed.
	bool climate_bare = true;
	// Meadow flowers that set no drift_scale take PlantGenerator.get_flower_drift's (drifts within drifts).
	bool flower_drifts = true;
	float rock_obstacle_min = 0.25f; // The smallest stone (its size) the plants keep out of.
	float rock_footprint_max = 32.0f; // The widest stone footprint expected: tiles fetch rocks this far past their reach.
	mutable RWLock rock_lock; // obstacle_grid, which get_litter_drift_at reads on any thread.
	Object *_get_rock_field() const;
	Array paths; // Worn paths (VegetationPaths): Dictionaries of points, width, passes a year.
	VegetationPaths path_grid; // paths and the world's game trails.
	Array world_trails; // WorldStand.get_trails() as last read.
	uint64_t trails_seen = 0;
	double trails_check = 0.0;
	void _read_world_trails();
	void _follow_trails(double p_delta);
	PackedVector4Array stone_tops; // (x, top y, z, cap radius): where stone_top species grow.
	VegetationObstacles stone_top_grid;
	PackedVector3Array stone_top_normals; // Optional, one per stone_tops entry: the cap's surface normal.
	PackedVector3Array stone_top_grid_normals; // stone_top_normals matched to stone_top_grid.items.
	void _build_stone_tops();
	// Canopy closure and conifer share for the ground's litter (forest_floor_* globals).
	bool forest_floor_enabled = true;
	Ref<Texture2D> floor_texture;
	// Placed plants as ground colour beyond their range (vegetation_far_* globals).
	struct FarCell {
		float r = 0.0f, g = 0.0f, b = 0.0f, cover = 0.0f, range = 0.0f;
	};
	Ref<Texture2D> far_texture;
	static constexpr float CROWN_CELL = 8.0f;
	static constexpr float NEBKHA_CELL = 16.0f;
	static constexpr float COLONNADE_CELL = 16.0f; // One candidate log a cell for colonnade species (trees.md 5az).
	static constexpr float NEBKHA_CLEAR = 2.0f; // Desert shrubs placed by density keep this far from a mound's foot.
	static constexpr float NEBKHA_RADIUS = 2.7f; // A mound's radius over its height (terrain-gen: 2.4 to 3).
	static constexpr float NEBKHA_CROWN = 0.4f; // Its shrub's crown radius over the mound's radius.
	static constexpr float STEM_MARGIN = 0.03f; // Ground plants root this far clear of a stem's foot.
	LocalVector<Crown> crowns;
	// Shade weighed by stand closure and the conifer share, on half-metre cells (_build_stand()).
	LocalVector<float> stand_shade;
	LocalVector<float> stand_conifer;
	Vector2i stand_size;
	Rect2 stand_rect;
	HashMap<Vector2i, LocalVector<int>> crown_grid;
	// Leaf drifts (docs/ideas/vegetation.md, "Leaf drifts"): how the wind has gathered fallen leaves at a point, 1 as
	// they fell, more in hollows and at the feet of trunks, logs and rocks, less on crests and steep ground. Reads the
	// given crowns and logs (a placement's own, or the field's), the other field's logs and the rocks.
	static constexpr float DRIFT_CELL = 0.5f; // The placement caches the drift on cells this size.
	float _litter_drift(const TerrainDataMap3D *p_map, const VegetationObstacles &p_rocks, const HashMap<Vector2i, LocalVector<int>> &p_crown_grid, const LocalVector<Crown> &p_crowns, const HashMap<Vector2i, LocalVector<int>> &p_log_grid, const LocalVector<Deadwood> &p_logs, const VegetationField3D *p_other, const Vector2 &p_xz, const Vector2 &p_wind) const;
	float max_crown_radius = 0.0f;
	bool _in_stem(const Vector2 &p_xz, float p_margin) const;
	static float near_radius_published;
	void _publish_near_radius(float p_radius);
	static float _foot_radius(const Ref<Mesh> &p_mesh, float p_cap, const TypedArray<Array> *p_arrays = nullptr);
	static float _crown_base(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays = nullptr);
	static Array _surface_arrays(const Ref<Mesh> &p_mesh, int p_surface, const TypedArray<Array> *p_arrays);
	float _shade_at(const Vector2 &p_xz, float *r_conifer = nullptr) const; // No lock: main thread, or under crown_lock.

	Ref<Biome> biome;
	LocalVector<int> stand_disturbances; // WorldStand event ids this field reported (_report_stand_disturbances).
	LocalVector<Vector4> stand_disturbance_discs; // Their (x, z, radius, kind), to skip unchanged re-reports.
	LocalVector<float> stand_disturbance_years;
	void _report_stand_disturbances(bool p_clear_only);
	void _stand_discs(LocalVector<Vector4> &r_discs, LocalVector<float> &r_years) const;
	NodePath data_map;
	float tile_size = 32.0f;
	int seed = 0;
	bool populate_on_ready = true;
	// Editor preview (docs/ideas/editor-tools.md, A): in the scene being edited the field places its plants as in the
	// game, round the editor's view when streaming; nothing it places is saved.
	bool editor_preview = true;
	void _editor_ready();

	HashMap<uint64_t, Pattern> patterns;

	// Placement, split so tiles can be placed on worker threads (docs/ideas/vegetation-lod-streaming.md).
	struct PlaceSpecies {
		Ref<PlantSpecies> sp;
		float range = 0.0f; // The range it is drawn to (_species_range()).
		float reach = 0.0f; // Streaming: where its thinned tail ends (range times far_reach); otherwise the range.
		LocalVector<Ref<Mesh>> meshes;
		LocalVector<Ref<Mesh>> near_meshes;
		// Whether its first mesh is over HEAVY_TRIANGLES, counted every HEAVY_COUNT_FRAMES (_heavy_cell()): a tree of
		// many parts takes longer to count than all the tiles to look over, and changes with the season at most.
		mutable bool heavy = false;
		mutable uint64_t heavy_frame = UINT64_MAX;
		Pattern pattern;
		float footprint = 0.0f;
		float canopy_top = 0.0f;
		float stem_foot = 0.0f; // Crowned species: the foot radius of its first mesh (other plants keep out of it).
		float canopy_base = 0.0f; // Crowned species: the height of its first mesh's lowest foliage (unit scale).
		float spread = 0.0f; // Ground plants: the widest reach of its meshes' leaves from the stem (unit scale).
		float crown_max = 0.0f; // The largest crown radius it can place.
		float halo = 0.0f; // How far around a tile it must be placed for later species.
		int nebkha_slot = -1; // A nebkha shrub (meta "nebkha"): which of the mounds (hash modulo nebkha_count) it crowns.
		Vector2 colonnade; // A colonnade (meta "colonnade": slot spacing, longest log, m): placed in rows along vanished logs.
		bool desert_shrub = false; // A desert woody shrub placed by density: keeps off the nebkhas.
		Color far_color; // Linear; alpha: how much ground it hides far away.
		Color far_albedo; // Linear: its leaves' mean albedo as the plant shader draws them (far_shell); alpha 0: unknown.
		LocalVector<PackedFloat32Array> deadwood_axes; // Per variant: start, end, widest reach, then optionally the reach profile (mesh space); empty if not deadwood.
		LocalVector<PackedFloat32Array> deadwood_features; // Per variant: tree_deadwood_features (8 floats a record: kind, point, normal, half width; mesh space).
		LocalVector<PackedFloat32Array> deadwood_pits; // Per variant: the root pit (tree_root_pit: centre, radius, depth in mesh space) of an uprooted tree; empty if none.
		float deadwood_reach = 0.0f; // How far its logs reach from the plant's origin (times its largest scale); 0: not deadwood.
		LocalVector<PackedFloat32Array> root_stones; // Per variant: the stone its roots grow over (tree_root_stone: centre, half extents in mesh space); empty if none.
		bool canopy_after = false; // A later species adds crowns, logs or root stones, which leaf drifts are read from.
		float stone_reach = 0.0f; // How far a root stone reaches from the plant's origin (times its largest scale); 0: none.
		float frontal = 0.0f; // m2 a plant shows the wind at scale 1 (PlantSpecies.wind_frontal_area).
		bool wind_flag = false; // Meta "wind_flag": +X turned down the prevailing wind (flagged trees, krummholz).
		bool fall_downhill = false; // Meta "fall_downhill": +X turned down the fall line, +-fall_scatter (avalanche-thrown trees, trees.md 5bh).
		Vector2 fall_dir; // Meta "fall_dir" (world xz, unit): +X turned along it, +-fall_scatter (storm-thrown trees, trees.md 5am); zero none.
		float fall_scatter = 0.0f;
		float fall_water = 0.0f; // Meta "fall_to_water": that share turned +X toward the water (beaver-felled stems, trees.md 5au).
		float far_hull_range = 0.0f; // Meta "far_hull_range" (trees, trees.md 9b): past it each variant's mesh meta tree_far_hull is drawn instead.
		float far_top = 0.0f; // Trees (far_widen): the first mesh's top, for the skyline test (trees.md 9c).
		bool density_scaled = false; // Thinned by the quality levels (PlantSpecies.density_scaling).
		bool far_widen = false; // Meta "far_widen" (trees, trees.md 9a): the far tail's survivors widened in their transforms per tile.
		float clone_scale = 0.0f; // Meta "clone_scale" (m; aspen, trees.md 5bf): one variant per clone, clones as jittered cells this wide.
		bool bare_cover = false; // A plant of the cover (herb, grass, shrub; not a tree, not a bare-ground species): none on the climate's bare soil.
		bool graze_crop = false; // A herb the stock bite to the stubble under grazing pressure (not the grazing set, not docks, nettles or thistles).
		bool hay_cut = false; // A herb taller than a hay meadow's stubble (PlantGenerator species over 12 cm): cut when mown.
		int base_variants = 0; // hay_cut: meshes [0, base_variants) as grown, [base_variants, 2 base_variants) cut at the stubble.
		LocalVector<float> face_slopes; // Per variant, mesh meta "bank_face_slope" (radians; bank roots); empty: none.
		LocalVector<float> bank_slopes; // Per variant, mesh meta "tree_ground_slope".x (radians); empty: no bank forms.
		// Per variant, mesh meta "tree_fire_years" (years since the fire the tree was grown for, -1 unburnt); empty: none.
		// A tree takes the variant whose years are nearest the ground's burn age, unburnt ones off burns.
		LocalVector<float> fire_years;
		LocalVector<Vector2> fire_bands; // Per variant, mesh meta "tree_fire_band" (years from, to); empty: nearest years.
		float fire_years_max = 0.0f;
		// Per variant, mesh meta "tree_lightning_years" (a struck variant's years since the strike, -1 not struck); empty:
		// none. A tree under a recorded strike (WorldStand.strike_age_at) takes the struck variant nearest its age.
		LocalVector<float> strike_years;
		float strike_years_max = 0.0f;
		LocalVector<uint8_t> browsed; // Per variant: 1 for a browsed one (mesh meta tree_browse), empty when none is.
		// Per variant, mesh meta "tree_flood" (x the last flood's height on the stem, m; y years since; 0 and -1 for the
		// unflooded): empty when no variant carries one. A tree takes the variant nearest WorldWater.high_water_at's mark.
		LocalVector<Vector2> flood_marks;
		LocalVector<float> base_lifts; // Per variant, mesh meta "tree_base_lift" (m in mesh space: stilt roots, the origin that far above the ground); empty: none.
		Vector2 open_side; // Mesh meta "tree_open_side" (xz, unit) of its first mesh carrying it: turned to face the open (forest edges); zero none.
	};
	struct PlaceSetup {
		LocalVector<PlaceSpecies> species;
		TerrainDataMap3D *map = nullptr;
		Rect2 rect;
		Ref<Image> mask_img;
		Rect2 mask_rect;
		WorldExclusions exclusions; // keep-out areas for plants (WorldExclusion3D), a copy
		Ref<Image> biome_img; // the biome map (editor-tools.md D), read once
		Rect2 biome_rect;
		int biome_channel = -1;
		const VegetationField3D *other = nullptr;
		Transform3D to_local;
		Transform3D global_xf;
		float tile_size = 32.0f;
		int seed = 0;
		// The share of each species' density placed (editor-tools.md H): below 1 while an edit is being dragged, so
		// the tiles there come back quickly; the lowest ranks, so the full pass only adds plants.
		float preview_density = 1.0f;
		float max_footprint = 0.0f;
		float crown_max = 0.0f;
		float grid_cell = 1.0f;
		float sun_mean = 0.0f; // VegetationLight::sun_mean().
		Vector2 litter_skew; // crown_litter()'s downwind lean.
		Vector2 wind_dir; // The prevailing wind's heading (unit, xz, towards where it blows), or zero.
		float litter_reach = 0.0f; // How far past a crown its litter can land.
		float deadwood_reach = 0.0f; // The widest a log reaches from its origin plus the widest deadwood band of a species.
		VegetationObstacles obstacles; // Rocks the plants keep out of (a copy, for the worker threads).
		bool rocks_any = false; // The field has rocks (an obstacles array, or a rock_field) somewhere.
		float rock_reach = 0.0f; // How far past a tile's edge a placement there reads the rocks (with the halo).
		VegetationPaths paths; // Worn paths that thin and shorten the plants (a copy).
		GrassField3D::CropFieldMask crop_fields; // Crop fields nothing else grows in (a copy).
		VegetationObstacles stone_tops; // Caps of stones that stone_top species grow on (a copy).
		PackedVector3Array stone_top_normals; // Their surface normals, matched to stone_tops.items (empty: domes).
		VegetationHoles holes; // Openings in the ground (cave mouths): no plant there (a copy).
		LocalVector<Vector4> removals; // Plants taken away (add_plant_removal): x, z, radius, species (-1 any); a copy.
		// Surveyed plants (plant_survey, docs/ideas/survey-terrain.md item 2): each with its species, the variant nearest
		// its height and form and the scale to its height, by tile; generated crowned species keep out of a complete
		// survey's area.
		struct Known {
			Vector2 xz;
			float scale = 1.0f;
			float crown = 0.0f; // m, measured (0 unknown)
			float height = 0.0f; // m, measured
			int species = -1;
			int variant = 0;
		};
		LocalVector<Known> known;
		HashMap<Vector2i, LocalVector<int>> known_tiles;
		Rect2 known_area;
		bool known_complete = false;
		bool removed_at(const Vector2 &p_xz, int p_species) const {
			for (const Vector4 &r : removals) {
				if ((r.w < 0.0f || int(r.w) == p_species) && Vector2(r.x, r.y).distance_squared_to(p_xz) < r.z * r.z) {
					return true;
				}
			}
			return false;
		}
		const TerrainGenerator3D *dunes = nullptr; // The map's geology source when it has coastal dunes (PlantSpecies.RULE_DUNE); read only.
		const TerrainGenerator3D *coast = nullptr; // The map's geology source when it has a sea (PlantSpecies.RULE_TIDE_HEIGHT and the other coast rules); read only.
		float sea_y = 0.0f; // Its sea's surface, world y.
		// Loose sand at the surface (beach, coastal dune, sand sea: the geology's negative soil
		// depth), 0..1 on the generator's result grid. Only sand plants (the dune and coast rules)
		// grow on it; no stand, so no litter, on a dune.
		LocalVector<float> sand;
		int sand_nx = 0;
		int sand_ny = 0;
		Rect2 sand_rect;
		float sand_at(const Vector2 &p_xz) const;
		// Desert sand seas (PlantSpecies.RULE_SAND_MOBILITY): 0 stable to 1 moving, -1 off them, on the sand sea's
		// own grid; read whenever the generator has a sand sea.
		LocalVector<float> mobility;
		int mobility_nx = 0;
		int mobility_ny = 0;
		Rect2 mobility_rect;
		float mobility_at(const Vector2 &p_xz) const;
		// The sand sea's depth (m) on the same grid, read whenever the generator has a sand sea: species that are not
		// sand plants keep off where it lies over 5 to 30 cm.
		LocalVector<float> sea_depth;
		float sea_depth_at(const Vector2 &p_xz) const;
		// Oases (PlantSpecies.RULE_SPRING): read when a species uses the rule and the generator has a sand sea.
		DesertSprings springs;
		// Spring pools (spring_pools, PlantSpecies.RULE_POOL_DISTANCE): each pool's shore, world xz, and its bounds.
		LocalVector<PackedVector2Array> pools;
		LocalVector<Rect2> pool_bounds;
		float pool_distance(const Vector2 &p_xz, float p_reach) const;
		// Nebkhas (TerrainGenerator3D.get_nebkhas): (x, top y, z, mound height), on a grid of NEBKHA_CELL; each mound
		// carries one nebkha shrub at its top and keeps the other desert shrubs NEBKHA_CLEAR from its foot.
		PackedVector4Array nebkhas;
		HashMap<Vector2i, LocalVector<int>> nebkha_grid;
		int nebkha_count = 0;
		bool near_nebkha(const Vector2 &p_xz) const;
		// Years since the ground burnt (WorldFire.burn_age_at), -1 never, on a grid over the map, nearest cell; read
		// only when the fire contract has a provider and a species uses the burn rule or recovers from fire.
		LocalVector<float> burn;
		int burn_nx = 0;
		int burn_ny = 0;
		Rect2 burn_rect;
		float burn_at(const Vector2 &p_xz) const;
		// The current's speed (WorldWater.flow_at, m/s) on FLOW_CELL cells where the map holds water or borders it,
		// read when a species uses the flow rule; 0 off those cells.
		HashMap<Vector2i, float> flow;
		float flow_at(const Vector2 &p_xz) const;
		// Stand age and disturbance (WorldStand), read when a species uses the stand rules: years (-1 old growth) and
		// kind on the same kind of grid, nearest cell, and the distinct stand rules of the species (age range, age
		// fade, kind range, kind fade) to tell which changes move a species across its range.
		struct StandRule {
			Vector2 age;
			float age_fade = 0.0f;
			Vector2 kind;
			float kind_fade = 0.0f;
			bool operator==(const StandRule &p_o) const { return age == p_o.age && age_fade == p_o.age_fade && kind == p_o.kind && kind_fade == p_o.kind_fade; }
		};
		// Lightning strikes on trees (WorldStand.get_strikes_in: x, z, age), copied for the placing threads, in 16 m cells;
		// read when a species carries struck variants.
		LocalVector<Vector3> strikes;
		HashMap<Vector2i, LocalVector<uint32_t>> strike_cells;
		float strike_at(const Vector2 &p_xz) const;
		// Deer browsing pressure (WorldStand.browse_at, 0..1), sampled for the placing threads over rect; read when a
		// species carries browsed variants.
		LocalVector<float> browse;
		Rect2 browse_rect;
		int browse_nx = 0;
		int browse_ny = 0;
		float browse_at(const Vector2 &p_xz) const;
		LocalVector<StandRule> stand_rules;
		LocalVector<float> stand_age;
		LocalVector<uint8_t> stand_kind;
		// Deer browsing pressure (WorldStand.browse_at, RULE_BROWSE) on the same grid, read when a species uses the
		// rule; the distinct browse rules (range x, y; fade z) tell which changes matter.
		LocalVector<Vector3> browse_rules;
		LocalVector<float> stand_browse;
		float browse_cell(int p_cell) const { return p_cell < 0 || stand_browse.is_empty() ? 0.0f : stand_browse[p_cell]; }
		// Boar rooting (WorldStand.rooting_age_at, RULE_ROOTING: years since, -1 never) on the same grid, read when a
		// species uses the rule.
		LocalVector<Vector3> rooting_rules;
		LocalVector<float> stand_rooting;
		float rooting_cell(int p_cell) const { return p_cell < 0 || stand_rooting.is_empty() ? -1.0f : stand_rooting[p_cell]; }
		bool rooting_differs(float p_a0, float p_a1) const;
		int stand_nx = 0;
		int stand_ny = 0;
		Rect2 stand_rect;
		int stand_cell(const Vector2 &p_xz) const;
		bool stand_differs(float p_age0, int p_kind0, float p_age1, int p_kind1) const;
		bool browse_differs(float p_b0, float p_b1) const;
		// Signed metres from the forest canopy's edge (RULE_FOREST_EDGE), positive inside, on a grid of 2 m or more over
		// the map, bilinear; read when a species uses the rule. Empty: no canopy (-1000 everywhere).
		LocalVector<float> edge;
		int edge_nx = 0;
		int edge_ny = 0;
		Rect2 edge_rect;
		float edge_at(const Vector2 &p_xz) const;
		Vector2 edge_open(const Vector2 &p_xz) const; // Unit xz down the edge distance (towards the open); zero where flat.
	};
	struct FarAdd {
		Vector2 xz;
		Color color; // Linear; alpha: the species' far cover.
		float area = 0.0f; // Ground hidden, times the far cover.
		float range = 0.0f;
	};
	struct TileOut {
		struct Species {
			LocalVector<LocalVector<Transform3D>> xforms; // Per variant, field-local.
			LocalVector<LocalVector<Color>> customs;
			LocalVector<Vector3> positions;
		};
		Vector2i tile;
		LocalVector<Species> species;
		LocalVector<Crown> crowns;
		LocalVector<FarAdd> far;
		LocalVector<Deadwood> deadwood;
		LocalVector<Vector3> shelter; // Per plant that shelters sand: global x, z, and its frontal area (m2).
		int count = 0;
	};
	void _publish_deadwood(const LocalVector<const LocalVector<Deadwood> *> &p_lists);
	void _read_plant_survey(PlaceSetup &r_setup) const;
	DesertSprings springs_seen; // The last setup's springs, for get_spring_wetness_at() and get_springs().
	bool _make_setup(PlaceSetup &r_setup);
	float _species_range(const Ref<PlantSpecies> &p_species, real_t p_pixel_angle) const;
	static void _read_sand(const TerrainGenerator3D *p_gen, PlaceSetup &r_setup);
	static void _read_sand_mobility(const TerrainGenerator3D *p_gen, PlaceSetup &r_setup);
	void _read_burn_age(PlaceSetup &r_setup) const;
	void _read_water_flow(PlaceSetup &r_setup) const;
	static constexpr float FLOW_CELL = 1.0f;
	void _read_stand(PlaceSetup &r_setup) const;
	void _read_strikes(PlaceSetup &r_setup) const;
	void _read_forest_edge(PlaceSetup &r_setup) const;
	static bool _context_only(const PlantSpecies *p_sp);
	// The last setup's context grids (burn ages, stand, forest edge), for reads outside placement (sward_at).
	PlaceSetup context;
	bool context_valid = false;
	mutable RWLock context_lock; // Read by the grass's workers (sward_grid_run()).
	void _copy_context(const PlaceSetup &p_setup);
	float _context_weight(const PlantSpecies *p_sp, const Vector2 &p_xz) const;
	static void _edge_row(void *p_job, uint32_t p_row);
	static constexpr float EDGE_CLOSED = 0.35f; // Canopy species' summed density times suitability that counts as forest.
	Rect2 _update_stand(PlaceSetup &r_setup, const Rect2 &p_area) const;
	// p_rocks: the rocks round these tiles (a rock_field's), read in place of p_setup.obstacles.
	// The top edge of a steep drop near a point (_bank_edge()).
	struct BankEdge {
		float drop = 0.0f;
		Vector2 dir;
		float ahead = 0.0f;
		float face = 0.0f;
	};
	// What one species leaves to the later ones on one tile of ground, each with the pattern point it came from.
	struct GroundTile {
		struct Plant {
			Vector2 from;
			Placed placed;
		};
		struct Tree {
			Vector2 from;
			Crown crown;
		};
		struct Wood {
			Vector2 from;
			Deadwood wood;
		};
		LocalVector<Plant> plants;
		LocalVector<Tree> trees;
		LocalVector<Wood> wood;
		bool is_empty() const { return plants.is_empty() && trees.is_empty() && wood.is_empty(); }
	};
	// The ground streamed tiles are placed over, shared by their jobs: a species' plants on a tile of it are the same
	// whichever job places them, so each is placed once (docs/ideas/vegetation-lod-streaming.md, "Shared ground").
	struct StreamGround {
		struct Species {
			BinaryMutex mutex;
			ConditionVariable placed; // A tile claimed by one job is in.
			HashMap<Vector2i, GroundTile *> tiles; // nullptr: a job is placing it. Its plants never change once in.
			HashMap<Vector2, BankEdge> banks; // RULE_BANK_EDGE at a point: over 300 height reads each.
		};
		LocalVector<Species *> species;
		GroundTile bare; // Every tile with nothing on it.
		SafeNumeric<uint64_t> placed_count; // get_stream_ground_stats()
		SafeNumeric<uint64_t> shared_count;
		SafeNumeric<uint64_t> alone_count;
		void erase(Species &r_species, const Vector2i &p_tile);
		bool claim(int p_species, const Vector2i &p_tile);
		StreamGround(uint32_t p_species);
		~StreamGround();
	};
	// What one species of _place() leaves to the next, so a placement can stop between species and go on (_place_run()).
	struct PlaceRun {
		bool started = false;
		bool known_seeded = false; // the surveyed plants are in the footprint grid
		int next_species = 0;
		int next_tile = 0; // In next_species' halo, row by row.
		const WorldGround *frost_ground = nullptr;
		HashMap<Vector2i, float> bare_cells;
		HashMap<Vector2i, float> july_cells;
		HashMap<Vector2i, LocalVector<int>> grid;
		LocalVector<Placed> placed;
		LocalVector<Crown> local_crowns;
		HashMap<Vector2i, LocalVector<int>> local_crown_grid;
		LocalVector<Deadwood> local_deadwood;
		HashMap<Vector2i, LocalVector<int>> local_deadwood_grid;
		HashMap<Vector2i, float> drift_cache;
		// next_species' halo where its ground is shared: each tile's plants, and those that are this run's own (cut off by its reach).
		StreamGround *ground = nullptr;
		int halo_species = -1; // The species the next three are of.
		bool halo_in = false; // Every tile of it round the run's own is in: they are taken, and its own placed, in rows.
		LocalVector<const GroundTile *> halo_tiles;
		LocalVector<GroundTile *> own_tiles;
		void free_own_tiles();
		~PlaceRun() { free_own_tiles(); }
	};
	// The next tile of a shared halo for this run to place, claimed for all when r_claimed; -1: every tile is in.
	static int _ground_next(PlaceRun &r_run, int p_species, const Rect2i &p_halo_tiles, const Rect2i &p_core, const Rect2 &p_reach, float p_tile_size, bool &r_claimed);
	static void _ground_store(PlaceRun &r_run, int p_species, const Vector2i &p_tile, int p_index, bool p_claimed, GroundTile *p_ground);
	static BankEdge _ground_bank(StreamGround *p_ground, int p_species, const TerrainDataMap3D *p_map, const Vector2 &p_xz, bool p_face);
	bool _ground_shared(const PlaceSetup &p_setup, int p_species) const;
	void _place(const PlaceSetup &p_setup, const Rect2i &p_tiles, bool p_halo, LocalVector<TileOut> &r_tiles, const VegetationObstacles *p_rocks = nullptr) const;
	bool _place_run(const PlaceSetup &p_setup, const Rect2i &p_tiles, bool p_halo, LocalVector<TileOut> &r_tiles, const VegetationObstacles *p_rocks, PlaceRun &r_run, uint64_t p_deadline_usec) const;
	// Main thread: the rock_field's stones (and the obstacles array's) within reach of placements in p_core, into
	// r_grid. False without a rock_field.
	Ref<VegetationRocks> _rock_store(Object *p_rocks);
	bool _rocks_ready(const PlaceSetup &p_setup, const Rect2 &p_core); // Whether _rocks_for() answers without the frame waiting.
	// p_share: the store itself, for a caller that places here and now; else a copy of the stones near, for a worker.
	bool _rocks_for(const PlaceSetup &p_setup, const Rect2 &p_core, bool p_share, VegetationObstacles &r_grid);
	// Draw blocks (raster): a streamed tile's records join one MultiMesh per species, variant and form for a block of
	// draw_block_size metres, which the GPU culls, LODs and fades per record (docs/ideas/gpu-driven-plants.md,
	// "Draw blocks"). r_blocks takes the tile's share (none passed: cells as before).
	struct BlockRef {
		Vector4i key; // x: species | variant << 12 | pass << 22, y, z: the block, w: a near mesh on demand's code + 1
		uint32_t member = 0;
		uint64_t lazy = 0; // its lazy_near entry (near meshes on demand), which then holds the member's place
	};
	// The forms a block's key names: the plant as it stands, its near mesh, its crown hull, and the plant from its near
	// range on (near meshes on demand: once the near mesh is there).
	enum DrawPass {
		DRAW_PASS_FAR,
		DRAW_PASS_NEAR,
		DRAW_PASS_HULL,
		DRAW_PASS_FAR_SWAPPED,
	};
	static constexpr int DRAW_PASS_MASK = 7; // its bits in the key
	void _commit_species(const PlaceSetup &p_setup, const TileOut &p_tile, int p_species, LocalVector<MultiMeshInstance3D *> &r_nodes, float p_max_rank = 1.0f, LocalVector<BlockRef> *r_blocks = nullptr);
	// A cell's node for p_pass (0 far, 1 near, 2 hull) over p_span metres, its ranges set as _commit_species() sets them.
	MultiMeshInstance3D *_cell_node(const PlaceSetup &p_setup, int p_species, int p_variant, int p_pass, const Ref<Mesh> &p_draw_mesh, bool p_near_swap, bool p_hull, float p_span, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs, const String &p_name);
	// A block's MultiMesh holds a slot range per member (a tile's records of the species, variant and form), so a tile
	// committed again or dropped rewrites only its own range (multimesh_set_buffer_range(); Unreal's GPU Scene and
	// Frostbite keep fixed per-primitive slots the same way); unused slots hold hidden records (no box any view keeps).
	// A member that fits no free range waits in a cell of its own until the block is rebuilt, within a per-frame budget.
	struct DrawBlock {
		struct Member {
			LocalVector<Transform3D> xforms;
			LocalVector<Color> customs;
			uint32_t slot = UINT32_MAX; // first record of its range in the block's MultiMesh, UINT32_MAX: none
			uint32_t cap = 0; // records the range holds (more than xforms: room for the tile's next, larger commit)
			MultiMeshInstance3D *overflow = nullptr; // its own cell until the block is rebuilt with it
			// Made once (_draw_block_prepare()): its records in multimesh_set_buffer()'s layout, its box, its largest scale.
			Vector<float> packed;
			AABB box;
			real_t bias = 0.0;
		};
		HashMap<uint32_t, Member> members;
		LocalVector<MultiMeshInstance3D *> nodes;
		Ref<Mesh> draw_mesh;
		uint32_t total = 0; // records, as last flushed
		bool dirty = false;
		bool sparse = false; // fewer than MM_RECORDS_PER_RECORD_FADE: drawn in its parent
		bool rebuild_queued = false; // in draw_blocks_rebuild
		Ref<MultiMesh> mm; // the slotted MultiMesh nodes[0] draws; null: built whole (parents, boned meshes, none yet)
		uint32_t capacity = 0;
		LocalVector<Vector2i> free_ranges; // x: first slot, y: count; sorted, merged
		LocalVector<Vector2i> released; // ranges of members gone since the last flush (hidden at the flush)
		LocalVector<MultiMeshInstance3D *> released_nodes; // overflow cells of members gone (freed at the flush)
		AABB aabb; // the records' (the MultiMesh's custom AABB: hidden records lie far outside it)
		real_t lod_bias = 0.0;
	};
	// Key bit of a parent (DRAW_BLOCK_FAN x DRAW_BLOCK_FAN blocks), which draws its sparse blocks as one.
	static constexpr int DRAW_BLOCK_PARENT = 1 << 30;
	static constexpr int DRAW_BLOCK_FAN = 4;
	// RenderForwardClustered's MM_CULL_MIN_INSTANCES: from this many records a MultiMesh is culled, LODed and faded per
	// record on the GPU.
	static constexpr uint32_t MM_RECORDS_PER_RECORD_FADE = 64;
	HashMap<Vector4i, DrawBlock> draw_blocks;
	PlaceSetup placed_setup; // populate()'s: what its blocks are rebuilt with (the species without their patterns)
	bool placed_setup_valid = false;
	LocalVector<Vector4i> draw_blocks_dirty;
	LocalVector<Vector4i> draw_blocks_rebuild; // blocks with overflow cells, rebuilt as the budget allows
	// Main-thread time a streamed frame's block rebuilds may take; a block past it keeps its members in cells (no hole).
	static constexpr uint64_t DRAW_BLOCK_BUDGET_USEC = 1000;
	uint32_t block_frame_patches = 0; // get_stream_frame_stats(): members written into a range
	uint32_t block_frame_overflow = 0; // members put in cells of their own
	uint32_t block_frame_rebuilds = 0;
	void _draw_block_free_nodes(DrawBlock &r_blk);
	// Records join their key's block (made as needed), or leave it; both show at the next flush, in one frame.
	BlockRef _draw_block_add(const Vector4i &p_key, const Ref<Mesh> &p_draw_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs);
	void _draw_block_remove(const BlockRef &p_ref);
	MultiMeshInstance3D *_draw_block_node(const PlaceSetup &p_setup, const Vector4i &p_key, const Ref<Mesh> &p_draw_mesh, float p_span, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs, const String &p_suffix);
	bool _tree_blocks(const PlaceSpecies &p_species, const Ref<Mesh> &p_mesh) const; // Drawn per tree in blocks (heavy meshes, near swaps, crown hulls).
	bool _hull_drawn(const PlaceSpecies &p_species, const Ref<Mesh> &p_mesh, float p_span) const;
	void _draw_blocks_split(); // populate()'s blocks as a cell per member, while rays trace them (_rays_traced()).
	// The block's slotted MultiMesh rebuilt with every member: each one's range with room to grow, spare after.
	void _draw_block_build_slotted(const PlaceSetup &p_setup, DrawBlock &r_blk, const Vector4i &p_key, float p_span);
	// A member written into a free range of the block's MultiMesh; false when none fits.
	bool _draw_block_place(DrawBlock &r_blk, DrawBlock::Member &r_member);
	void _draw_block_hide(DrawBlock &r_blk, const Vector2i &p_range);
	static void _draw_block_prepare(const DrawBlock &p_blk, DrawBlock::Member &r_member);
	// A slotted block node's records, from its members (true), for queries that would read the MultiMesh.
	bool _draw_block_records(const MultiMeshInstance3D *p_node, LocalVector<Transform3D> &r_xforms, LocalVector<Color> &r_customs) const;
	uint64_t stream_frame_usec = 0; // get_stream_frame_stats()
	uint64_t block_frame_usec = 0;
	uint32_t block_frame_nodes = 0;
	uint32_t draw_block_nodes_built = 0;
	uint32_t draw_block_serial = 0;
	float draw_block_size = 32.0f;
	bool draw_blocks_active = false; // As last decided by _draw_blocks_wanted() for the commits since.
	bool _draw_blocks_wanted() const;
	void _draw_blocks_flush(const PlaceSetup *p_setup = nullptr);
	void _draw_blocks_release(LocalVector<BlockRef> &r_refs);
	void _draw_blocks_clear();
	void _draw_block_node_added(MultiMeshInstance3D *p_node, int p_pass, const Ref<Mesh> &p_draw_mesh);
	void _draw_block_node_free(MultiMeshInstance3D *p_node);
	void _draw_blocks_recommit(); // Path tracing or ray traced GI switched: every streamed tile's records back to cells, or into blocks.
	Vector3 stream_eye; // The stream centre when tiles were last committed (skyline trees, trees.md 9c).
	bool stream_eye_valid = false;
	float quality_density = 1.0f; // rendering/vegetation/undergrowth_density as last applied
	void _follow_quality_density();
	// p_edge_hides: past the map's edge nothing is known, so a line that leaves the map before the ground rises over it
	// counts as hidden (the far band, whose trees reach the map's edge).
	static bool _on_skyline(const TerrainDataMap3D *p_map, const Vector3 &p_eye, const Vector3 &p_top, bool p_edge_hides = false);
	// The maps from the placed crowns and far colour: computed anywhere, applied on the main thread.
	struct Maps {
		Rect2 maps_rect; // Canopy, stand shade, forest floor.
		Rect2 far_rect;
		bool want_canopy = false;
		bool want_floor = false;
		bool want_far = true;
		LocalVector<Crown> crowns;
		HashMap<Vector2i, LocalVector<int>> grid;
		float max_radius = 0.0f;
		Ref<Image> canopy;
		LocalVector<float> stand_shade;
		LocalVector<float> stand_conifer;
		Vector2i stand_size;
		Ref<Image> floor;
		Ref<Image> far;
		float far_range = 0.0f;
		LocalVector<Vector4> canopy_losses; // Snapshot of the field's (x, z, radius, leaf area kept).
		// Where the forest floor can lie (the floor map only): the data map's slope and the geology's loose sand,
		// as the last placement's context holds it (PlaceSetup.sand).
		const TerrainDataMap3D *ground = nullptr;
		PlaceSetup sand;
	};
	void _maps_wants(Maps &r_maps) const;
	// Felled crowns (add_canopy_loss()): x, z, radius, the share of leaf area kept. Every repaint of the canopy
	// (WeatherMap3D.canopy_map) and the crowns' shade takes them out again.
	LocalVector<Vector4> canopy_losses;
	LocalVector<Vector4> plant_removals; // add_plant_removal(): x, z, radius, species.
	Rect2 removal_dirty;
	void _read_biome(PlaceSetup &r_setup) const;
	Rect2 exclusion_dirty; // keep-out areas changed there (WorldContracts exclusions_changed)
	void _on_exclusions_changed(const Rect2 &p_area);
	void _on_biome_changed();
	Rect2 mask_dirty; // density mask painted there (notify_density_mask_changed): its tiles are placed again
	// Edit preview (editor-tools.md H): mask strokes and keep-out drags come in bursts; while one lasts, streamed tiles
	// are placed at EDIT_PREVIEW_DENSITY, and once it has been quiet for EDIT_QUIET_USEC they are placed again in full.
	static constexpr float EDIT_PREVIEW_DENSITY = 0.25f;
	static constexpr uint64_t EDIT_QUIET_USEC = 400000;
	uint64_t edit_last_usec = 0;
	bool edit_burst = false;
	bool edit_populate_waiting = false;
	bool _edit_note();
	void _edit_quiet_check();
	void _edit_quiet_fired();
	static void _apply_canopy_losses(LocalVector<Crown> &r_crowns, const LocalVector<Vector4> &p_losses, int p_from = 0);
	static void _compute_maps(Maps &r_maps, const LocalVector<const LocalVector<Crown> *> &p_crowns, const LocalVector<const LocalVector<FarAdd> *> &p_far);
	void _apply_maps(Maps &p_maps);
	// The plant cover seen from far above for distant terrain (terrain_cover_* globals,
	// TerrainMaterial3D's far blend), from the species' rules over the whole map.
	bool cover_map_enabled = false;
	NodePath cover_grass;
	TypedArray<NodePath> cover_grass_layers; // More GrassField3D under cover_grass, top down (an undercoat).
	float cover_cell = 4.0f;
	// Plants past their range as real volume (docs/ideas/vegetation.md, "Far plants as volume"):
	// leaf-like triangles, from the range out to far_volume_range. Not while streaming (far_reach, far_shell).
	bool far_volume = true;
	// Close-up bark (BarkDetail3D, ground detail): made and linked as an internal child when a species has trunks
	// (tree_colliders), so every forest gets it; tests switch it off.
	bool bark_detail = true;
	ObjectID bark_detail_node;
	void _update_bark_detail();
	float far_volume_range = 150.0f;
	// Streaming species past their range (docs/ideas/vegetation.md, "Far vegetation without bald ground"): a tail of
	// the same plants thinned with the square of the distance by rank and grown to hold their cover, out to
	// far_reach times the range (Ghost of Tsushima's far grass; Wohllaib GDC 2021). Each tile's cells hold only the
	// ranks its nearest point keeps, built again as the camera comes closer. 1: off (the old fade at the range).
	float far_reach = 3.0f;
	// Past the streamed tiles (docs/ideas/vegetation.md, "Far vegetation without bald ground"): the taller ranged
	// species (shrubs, heath, tall herbs) as columns from their own rules over the map, out to far_shell_range, so
	// slopes keep their scrub's dark patches and silhouette (the grass's far shell; the hedges' far bricks).
	// Streaming fields only. Tiles of two sizes (finer near), keyed x, z, level.
	bool far_shell = true;
	float far_shell_range = 4000.0f;
	bool far_shell_clumps = true; // The shell opens into clumps and gaps where its cells are fine enough.
	struct FarShellTile {
		MeshInstance3D *mi = nullptr;
		Vector2 built_at; // The centre its inner and outer edges were cut for.
		int columns = 0;
	};
	HashMap<Vector3i, FarShellTile> far_shell_tiles;
	int far_shell_columns = 0;
	bool _update_far_shell(const Vector2 &p_centre, uint64_t p_t0, uint64_t p_budget);
	struct FarShellKind {
		Ref<PlantSpecies> sp;
		float height;
		Color color;
		float cover; // At most.
		float reach; // m: where its own plants end (its range, else the field's stream radius).
	};
	struct FarShellJob {
		Vector3i key;
		Vector2 centre;
		float start = 0.0f;
		float range = 0.0f;
		bool clumps = true;
		LocalVector<FarShellKind> kinds;
		const TerrainDataMap3D *map = nullptr;
		Rect2 rect;
		float ground_y = 0.0f;
		Transform3D to_local;
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedColorArray colors;
		PackedInt32Array indices;
		int columns = 0;
		uint64_t due = 0; // The update (far_shell_clock) that takes it.
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	static constexpr uint32_t FAR_SHELL_JOBS = 4;
	static constexpr uint64_t FAR_SHELL_DUE = 12; // Updates from a tile's start to its place, however fast the workers are.
	static constexpr uint64_t FAR_SHELL_LATE = 60; // Updates more when the workers are behind, before the frame waits.
	uint64_t far_shell_clock = 0;
	LocalVector<FarShellJob *> far_shell_jobs;
	void _far_shell_kinds(LocalVector<FarShellKind> &r_kinds) const;
	static void _far_shell_build(void *p_job);
	void _far_shell_commit(const FarShellJob &p_job);
	float _far_shell_start() const;
	static Color _mesh_albedo(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays = nullptr);
	static Color _mesh_albedo_of(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays);
	static Color _image_opaque_mean(const Ref<Image> &p_image);
	static uint32_t _texture_look(const Ref<Texture2D> &p_texture);
	void _drop_far_shell_jobs();
	void _free_far_shell();
	Ref<StandardMaterial3D> _far_volume_mat() const;
	Ref<StandardMaterial3D> _far_leaf_mat() const; // Of _far_leaf_mesh().
	// Small species (PlantSpecies.detail_size > 0) drawn out to where they are still detail_pixels tall
	// (vegetation_detail.h; docs/ideas/ground-detail-vegetation.md).
	bool detail_reach = true;
	float detail_pixels = 3.0f;
	int detail_reference_height = 0; // px; 0: the viewport's own height.
	float detail_max_range = 40.0f;
	float far_volume_cell = 0.3f;
	Ref<StandardMaterial3D> far_volume_material;
	Ref<StandardMaterial3D> far_leaf_material;
	HashMap<uint32_t, Ref<ArrayMesh>> far_leaf_meshes; // By size, colour and range.
	Ref<ArrayMesh> _far_leaf_mesh(const Color &p_color, float p_half, float p_height, float p_begin) const;
	MultiMeshInstance3D *_far_volume_node(const PlaceSetup &p_setup, const TileOut &p_tile, int p_species);
	Ref<Texture2D> cover_texture;
	struct CoverJob {
		const PlaceSetup *setup = nullptr;
		bool climate_bare = false; // VegetationField3D.climate_bare: the climate's bare share thins the far sward and cover plants.
		// The grass layers, top down (cover_grass, then cover_grass_layers): rules and far colour (linear).
		LocalVector<Ref<PlantSpecies>> grass;
		LocalVector<Color> grass_far;
		LocalVector<const GrassField3D *> grass_nodes; // Their sand, tide and burn thinning (get_burn_cover_at()).
		float dry_season = 0.0f; // 0 to 1: how far the first grass field's season is dry (its effective dryness).
		Vector3 cured = Vector3(0.24f, 0.18f, 0.06f); // Linear: the far sward cured to straw (the first grass field's dry_color, shaded).
		Rect2 rect;
		int w = 0;
		int h = 0;
		uint8_t *out = nullptr;
		// Per species, the crowns' mean shade over its own pattern at a kept share of 0, 0.1 ... 1,
		// as -ln(1 - shade) so species add up.
		LocalVector<LocalVector<float>> crown_k;
		// Pass 0 writes the crowns per texel (k, conifer k, colour times k), blurred by the crown
		// size between the passes; pass 1 adds the plants and grass under them.
		int pass = 0;
		LocalVector<float> crowns; // 5 per texel.
		float plant_shade = 1.0f; // The far match's shade (far_match_view) on the plants' colour, as vegetation_far() gives it.
	};
	// The canopy map (docs/ideas/far-ring-occlusion-streaming.md, "Canopy map"): the tree canopy per cell over the whole
	// map for what draws the ground far past the trees' own far forms. Per cell: closure (1 - e^-k from the crowns'
	// shade over their own pattern, as the cover map), the canopy's top over the ground, the conifer share, and the
	// season's leaves and crown colour at the cell's height (WorldWeather.season_at; TreeGenerator.get_leaf_season).
	// Published as the shader globals terrain_canopy_map, terrain_canopy_color and terrain_canopy_rect.
	static constexpr float CANOPY_HEIGHT_SCALE = 64.0f; // m at 1.0 in the map's green channel
	static constexpr float CANOPY_K_MAX = 8.0f; // k at 255 in the stored per-species shade
	static constexpr float CANOPY_SEASON_STEP = 100.0f; // m between the heights the season is read at
	bool canopy_map_enabled = true;
	float canopy_cell = 32.0f;
	Ref<Texture2D> canopy_texture;
	Ref<Texture2D> canopy_color_texture;
	Rect2 canopy_rect;
	float tree_reach = 0.0f; // m from the camera where the trees' own forms end (vegetation_tree_reach)
	int canopy_w = 0;
	int canopy_h = 0;
	struct CanopySpecies {
		int preset = -1; // TreeGenerator preset (species meta "preset"); -1: leaves all year
		Vector3 leaf; // Linear: the crown from above in full leaf
		bool conifer = false;
		float height = 0.0f; // m: its canopy's top at its mean scale
	};
	LocalVector<CanopySpecies> canopy_species;
	LocalVector<Ref<PlantSpecies>> canopy_sp; // Per canopy species: its PlantSpecies.
	// Surveyed trees (plant_survey) of the canopy species, for the far trees: each drawn at its own place and height
	// past where its streamed form ends, as the far tiles' generated trees stand for the site rules' (the placed meshes
	// at their cheapest level of detail, as Unreal's World Partition "Instancing" HLOD layers replace them).
	struct CanopyKnown {
		Vector2 xz;
		float height = 0.0f; // m
		float shade = 0.0f; // m^2: its crown's area times its opacity (pi r^2 o), its share of the cell's k times the cell's area
		int species = -1; // canopy species
		int field_species = -1; // the field's species (for removals)
	};
	LocalVector<CanopyKnown> canopy_known;
	HashMap<int64_t, LocalVector<uint32_t>> canopy_known_cells; // per canopy cell (z * canopy_w + x): its records
	// Far trees (docs/ideas/steep-ranges.md, "Forest impostor band"): past where the streamed trees end, out to
	// far_trees_range, the canopy map's trees drawn one by one as octahedral impostors of their crown hulls (raster;
	// the hulls themselves when path traced), thinned with the square of the distance as the streamed tail is, the
	// survivors widened (Cook et al. 2007). Serious Sam 4's "forest imposters" between its near trees and the forest
	// splatted into the terrain (GDC 2019). Streaming fields only; tiles as the far shell's.
	bool far_trees = true;
	float far_trees_range = 4000.0f;
	static constexpr int FAR_TREE_VARIANTS = 8; // Season looks per species at most (heights where the season differs)
	struct FarTreeKind {
		// Per look: the raster impostor, and the mesh drawn when path traced (the crown hull, tree_far_hull, else the
		// species' last mesh). Broadleaves get a look per season band of the canopy map (canopy_band_color).
		// Baked on first use (_far_tree_look): only the looks of species with trees in the band cost anything.
		LocalVector<Ref<Mesh>> impostor;
		LocalVector<Ref<Mesh>> traced;
		LocalVector<Vector3> look_leaf; // Per look: the lobes' colour (linear), when recoloured
		LocalVector<float> look_keep; // Per look: the share of lobes kept
		Ref<Mesh> source; // The crown hull (or the species' last mesh)
		bool recolor = false; // looks are the hull recoloured (seasonal); else the source as it is
		bool valid = false;
		LocalVector<uint8_t> band_look; // Per canopy season band: its look; empty: look 0 everywhere
		float radius = 0.0f; // m: the crown at the species' mean scale
		float opacity = 1.0f;
		Vector2 scale = Vector2(1, 1); // The species' scale range.
		float d0 = 0.0f; // m: where the streamed tail's inverse-square thinning starts (half the range)
		float range = 0.0f;
		float reach = 0.0f;
		int field_species = -1; // The field's species it stands for
		bool dry_rooted = false; // Takes no standing water: kept off open water, as placement keeps it.
		float top = 0.0f; // m: the crown's top over the ground at scale 1 (skyline trees)
		bool skyline = true; // Species meta far_skyline (true): a crown on the skyline is not thinned.
	};
	LocalVector<FarTreeKind> far_tree_kinds; // Per canopy species; empty until built (_far_tree_kinds).
	bool far_tree_kinds_built = false;
	uint32_t far_tree_season_key = 0; // The season colours the kinds were baked for (_far_tree_season_key()).
	uint32_t _far_tree_season_key() const;
	static Ref<Mesh> _far_hull_recolor(const Ref<Mesh> &p_hull, const Vector3 &p_leaf, float p_keep);
	static float _crown_cover_share(float p_leaves);
	struct FarTreeTile {
		LocalVector<LocalVector<Transform3D>> xforms; // Per species and look (FAR_TREE_VARIANTS a species)
		Vector2 built_at;
		Vector3 built_eye; // The eye the skyline trees were found from
		bool built_eye_valid = false;
		uint64_t near_key = 0; // Which streamed tiles over it drew which trees when it was built (_far_near_keys())
		int trees = 0;
		int skyline_trees = 0; // Kept because their crowns break the skyline
	};
	HashMap<Vector3i, FarTreeTile> far_tree_tiles;
	// One MultiMesh per species and look for the whole band (not one per tile and species: a few hundred tiles of
	// 74 species made thousands of small buffers), filled from the tiles when they change.
	Node3D *far_tree_root = nullptr;
	LocalVector<MultiMeshInstance3D *> far_tree_mmi;
	bool far_tree_dirty = false;
	int far_tree_count = 0;
	int far_tree_skyline_count = 0; // Of far_tree_count: kept for the skyline
	Ref<Mesh> _far_tree_look(int p_species, int p_look);
	void _far_trees_publish();
	bool far_trees_traced = false;
	float _tree_end() const;
	float _far_tree_start(const FarTreeKind &p_kind) const;
	float _far_known_start(const FarTreeKind &p_kind) const;
	static float _far_known_end(const FarTreeKind &p_kind);
	bool _streamed_draws(const Vector2 &p_xz, int p_field_species) const;
	void _far_near_keys(HashMap<Vector3i, uint64_t> &r_keys) const;
	void _far_tree_kinds();
	bool _update_far_trees(const Vector2 &p_centre, uint64_t p_t0, uint64_t p_budget);
	void _build_far_tree_tile(const Vector3i &p_key, const Vector2 &p_centre, float p_start, FarTreeTile &r_tile);
	void _free_far_trees();
	LocalVector<uint8_t> canopy_k; // Per cell and canopy species: its crowns' k, 0..CANOPY_K_MAX as 0..255
	LocalVector<float> canopy_ground; // Per cell: the ground's height (the season is read at it)
	Vector2 canopy_ground_range;
	// Per season band (CANOPY_SEASON_STEP apart from canopy_ground_range.x) and canopy species: the crown colour from
	// above (linear) and its leaves (0 bare to 1 full), as _canopy_recolor() last worked them out.
	LocalVector<Vector3> canopy_band_color;
	LocalVector<float> canopy_band_leaves;
	LocalVector<Vector3> canopy_band_season; // Per band and species: leaf-out, autumn, fallen (get_leaf_season)
	LocalVector<Vector3> canopy_autumn; // Per canopy species: its autumn colour (linear)
	int canopy_bands = 0;
	int64_t canopy_season_day = -1;
	double canopy_season_check = 0.0;
	// A canopy build: everything it reads copied, so it can run on workers while the field streams on.
	struct CanopyJob {
		TerrainDataMap3D *map = nullptr;
		Ref<Image> mask_img;
		Rect2 mask_rect;
		WorldExclusions exclusions;
		Ref<Image> biome_img;
		Rect2 biome_rect;
		int biome_channel = -1;
		Rect2 rect;
		int w = 0;
		int h = 0;
		int samples = 2; // a side, per cell
		LocalVector<Ref<PlantSpecies>> sp;
		LocalVector<CanopySpecies> species;
		LocalVector<LocalVector<float>> crown_k; // per canopy species, as CoverJob.crown_k
		LocalVector<uint8_t> k; // out: per cell and species
		LocalVector<float> ground; // out: per cell
		// Surveyed trees (plant_survey): their own crowns' k per cell and canopy species, which stands for the site
		// rules' where the survey is complete (known_area) and adds to them elsewhere.
		LocalVector<float> known_k;
		Rect2 known_area;
		bool known_complete = false;
		LocalVector<CanopyKnown> known;
		WorkerThreadPool::GroupID group = WorkerThreadPool::INVALID_TASK_ID;
		uint64_t t0 = 0;
		SafeNumeric<uint64_t> row_usec; // the rows' own time, summed over the threads
	};
	CanopyJob *canopy_job = nullptr;
	void _canopy_finish();
	void _canopy_wait();
	void _canopy_clear();
	static void _canopy_row(void *p_job, uint32_t p_row);
	static LocalVector<float> _crown_k_table(const PlaceSpecies &p_ps, float p_tile_size);
	void _build_canopy(const PlaceSetup &p_setup, bool p_async = false);
	void _canopy_recolor();
	void _follow_canopy_season(double p_delta);
	float cover_shade = 1.0f; // The far shade the published cover map was built with.
	static void _cover_row(void *p_job, uint32_t p_row);
	void _build_cover(const PlaceSetup &p_setup);
	void _on_grass_far_color();
	mutable RWLock crown_lock; // Crowns and stand: another field reads them from its workers.

	// Streaming around a centre: tiles placed on WorkerThreadPool nearest first, committed on the
	// main thread within a time budget, freed past the radius.
	bool streaming = false;
	NodePath stream_target;
	float stream_radius = 200.0f;
	float stream_budget_msec = 2.0f;
	float stream_maps_radius = 96.0f;
	struct TileSpecies { // One species in a tile. Side by side, as every tile's are looked over each frame.
		int species = 0;
		bool committed = false;
		float keep = 1.0f; // The share of its plants (by rank) the tile's cells hold.
		float density = 1.0f; // The undergrowth share (quality_density) its cells were built at.
		float cell = 0.0f; // The heavy-mesh cell size its cells were cut at (0: not heavy).
		Vector3 eye; // The stream centre its skyline trees were judged from (trees.md 9c).
		LocalVector<MultiMeshInstance3D *> nodes;
		LocalVector<BlockRef> blocks; // Its records in draw blocks.
	};
	struct StreamTile {
		TileOut out;
		// The species with plants here, and those with crowns (_streamed_draws() asks for them wherever the tile is in
		// their reach): some 15 of a biome's 130. The others have nothing to add, thin out or free.
		LocalVector<TileSpecies> held;
		bool shows(int p_species) const;
		bool stale = false; // Placed before the ground (holes) or burn ages changed: its replacement is on the way.
		bool preview = false; // Placed at the edit preview's density: placed again in full once the edit stops.
		uint64_t flood_key = 0; // The flood marks over it when placed (_flood_key), for species that read them.
	};
	struct StreamJob {
		VegetationField3D *field = nullptr;
		Rect2i tiles; // A block of them where many are missing.
		float density = 1.0f; // stream_setup.preview_density when queued
		VegetationObstacles rocks; // The rock_field's stones round the tile (own_rocks), fetched before it starts.
		bool own_rocks = false;
		LocalVector<TileOut> out;
		PlaceRun *run = nullptr; // Where the placement stopped between slices; made and freed on the workers.
		StreamGround *ground = nullptr; // stream_ground when queued.
		real_t order = 0.0; // _stream_order(), kept up to date while the job waits in stream_queue.
		SafeFlag done; // No worker touches the job any more.
		SafeFlag cancel; // Its tiles are no longer wanted: `out` is not whole.
	};
	// A worker's turns at the jobs: each takes the nearest waiting job, runs one slice of it and queues the next turn.
	struct StreamRunner {
		VegetationField3D *field = nullptr;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID; // The turn queued last.
		WorkerThreadPool::TaskID prev_task = WorkerThreadPool::INVALID_TASK_ID; // The turn that queued it, waited for by it.
		bool ended = false;
	};
	static constexpr int STREAM_BLOCK_MAX = 4; // A job's tiles, each way.
	static constexpr uint64_t STREAM_SLICE_USEC = 4000; // A tile job's slice (whole halo tiles: one can run longer).
	Mutex stream_queue_mutex; // Guards stream_queue, every job's order and every runner.
	LocalVector<StreamJob *> stream_queue; // Jobs no worker is at.
	LocalVector<StreamRunner *> stream_runners;
	static void _stream_run(void *p_runner);
	void _stream_runners_start();
	void _stream_runners_reap(bool p_wait);
	void _stream_job_cancel(StreamJob *p_job);
	StreamGround *stream_ground = nullptr; // What new jobs share; replaced when the setup or the ground under it changes.
	LocalVector<StreamGround *> stream_ground_old; // Replaced ones that jobs still read.
	uint32_t stream_ground_trim = 0; // The species _stream_ground_trim() looks at next; past the last: at rest.
	Vector2 stream_ground_trim_at; // Where the centre was when it last began.
	static constexpr float STREAM_GROUND_TRIM = 32.0f; // How far the centre moves before it begins again (m).
	void _stream_ground_reset();
	void _stream_ground_trim(const Vector2 &p_centre);
	HashMap<Vector2i, StreamTile *> stream_tiles;
	LocalVector<StreamJob *> stream_jobs;
	PlaceSetup stream_setup;
	bool stream_setup_valid = false;
	// Still shots: once streaming round the camera has settled, no more streaming until it moves 0.5 m.
	bool still_shot = false;
	bool still_frozen = false;
	Vector3 still_at;
	ObjectID hole_source; // The generator whose holes_changed this field follows.
	Rect2 holes_dirty; // Ground opened or closed since the streamed tiles were placed (no area: none).
	void _follow_holes(TerrainDataMap3D *p_map);
	void _on_holes_changed(const Rect2 &p_rect);
	void _on_crop_fields_changed();
	bool stream_maps_dirty = false;
	double stream_maps_wait = 0.0;
	Vector2 stream_maps_centre = Vector2(1e30f, 1e30f);
	bool stream_idle = false;
	double stream_frame_max_msec = 0.0; // The slowest frame of _stream_update(), for the bench.
	uint32_t stream_busy_why = 0; // Why the last _stream_update() was not idle, for the bench: 1 commits over budget, 2 missing tiles, 4 jobs, 8 far shell, 16 maps dirty, 32 maps job.
	double stream_publish_msec = 0.0;
	struct StreamMapsJob {
		VegetationField3D *field = nullptr;
		Maps maps;
		LocalVector<const LocalVector<Crown> *> crowns;
		LocalVector<const LocalVector<FarAdd> *> far;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
		SafeFlag done;
	};
	StreamMapsJob *stream_maps_job = nullptr;
	LocalVector<StreamTile *> stream_graveyard; // Freed tiles the maps job may still read.
	static void _stream_maps_job(void *p_job);
	void _stream_maps_finish();
	void _stream_update(double p_delta);
	void _stream_free_species(TileSpecies &r_held);
	void _stream_clear();
	void _stream_publish(const Vector2 &p_centre);
	Vector3 _stream_centre() const;
	// The viewers the tiles stream round (docs/ideas/world-links.md, "Streaming sources"): the stream centre at
	// stream_radius plus every StreamingSource3D driving vegetation; read once per _stream_update().
	StreamingViews stream_views;
	Node3D *_stream_default_viewer() const;
	// The order a tile is placed or committed in, lower first: the best priority of the views reaching it, then the
	// share of that view's reach; past every reach (kept by the hysteresis), after them by margin.
	real_t _stream_order(const Rect2 &p_rect) const;
	void _stream_read_ahead();
	Vector2 stream_ahead; // Where the viewing camera looks, flat; zero: no direction counts.
	real_t stream_ahead_angle = Math::PI; // Half its angle of view, with a margin.
	bool _stream_behind(const Rect2 &p_rect) const;
	Vector2 stream_ahead_from;
	Vector3 _stream_nearest_eye(const Rect2 &p_rect) const;
	LocalVector<MultiMeshInstance3D *> generated;
	// Far cells drawing impostors (PlantGenerator.make_impostor): raster only, so under path
	// tracing they draw the plant's mesh instead (the impostor's "impostor_of").
	LocalVector<MultiMeshInstance3D *> impostor_cells;
	LocalVector<Ref<Mesh>> impostor_meshes; // Per cell.
	// Near meshes on demand (PlantSpecies.near_mesh_source): per far cell, by its instance id, the
	// plants it holds, so the near cell is built once the source has the mesh.
	struct LazyNear {
		// In draw blocks: the cell's records are members, in the far form's block (DRAW_PASS_FAR, or DRAW_PASS_FAR_SWAPPED
		// while its near mesh draws) and in that near mesh's; else two nodes.
		bool in_block = false;
		bool near_drawn = false;
		BlockRef far_ref;
		BlockRef near_ref;
		Ref<Mesh> far_mesh;
		MultiMeshInstance3D *far = nullptr;
		MultiMeshInstance3D *near = nullptr;
		ObjectID source;
		int key = 0;
		int variant = 0;
		float range = 0.0f;
		Vector3 centre; // Global, where the visibility range measures from.
		LocalVector<Transform3D> xforms;
		LocalVector<Color> customs;
		int glaze_band = 0; // The near mesh's glaze band (TreeGenerator::glaze_band of WorldWeather.glaze_at).
		int season_band = 0; // Its local season band (TreeGenerator.near_season_band of WorldWeather.season_at).
	};
	HashMap<uint64_t, LazyNear> lazy_near; // By the far node's instance id, or in draw blocks LAZY_BLOCK | a serial.
	static constexpr uint64_t LAZY_BLOCK = uint64_t(1) << 63;
	uint64_t glaze_checked_usec = 0;
	int near_waiting = 0; // Lazy near cells in reach still without their near mesh (the last _lazy_near_update).
	bool has_near_swap = false; // Some cells swap to near meshes (their margins follow path tracing).
	void _set_swap_margins(bool p_traced);
	void _lazy_near_update(const Vector3 &p_camera);
	static real_t _lod_scale(const LocalVector<Transform3D> &p_xforms); // A plant cell's lod_record_scale: its biggest plant's scale.
	static int64_t _mesh_triangles(const Ref<Mesh> &p_mesh);
	// Species whose mesh has more triangles than this are drawn in cells of HEAVY_CELL metres near the camera, so
	// each cell picks its own mesh LOD, coarser with the tile's distance (_heavy_cell(); _commit_species()).
	static constexpr int64_t HEAVY_TRIANGLES = 50000;
	static constexpr uint64_t HEAVY_COUNT_FRAMES = 64;
	static constexpr float HEAVY_CELL = 16.0f;
	float _heavy_cell(const PlaceSpecies &p_species, const Vector2i &p_tile, float p_tile_size) const;
	void _lazy_near_drop(MultiMeshInstance3D *p_far);
	void _lazy_near_free(LazyNear &p_cell);
	void _fill_cell(const Ref<MultiMesh> &p_mm, const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs);
	static void _write_cell(const Ref<MultiMesh> &p_mm, const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs);
	// The plants of the cells drawn with a mesh that get_instances_near() or get_trunks_near() asked for. Games ask a few
	// times a second, and a MultiMesh read back waits until the render thread has drawn everything queued.
	struct CellRecords {
		uint32_t version = 0; // MultiMesh::get_records_version() they are of.
		LocalVector<Transform3D> xforms;
		LocalVector<Color> customs;
	};
	mutable HashMap<ObjectID, CellRecords> cell_records; // By MultiMesh.
	mutable HashSet<ObjectID> asked_meshes;
	mutable uint32_t cell_records_sweep = 256; // Entries at which those of freed MultiMeshes go.
	CellRecords &_keep_cell_records(const Ref<MultiMesh> &p_mm) const;
	const CellRecords &_cell_records(const Ref<MultiMesh> &p_mm) const;
	const LocalVector<Transform3D> &_cell_transforms(const Ref<MultiMesh> &p_mm, LocalVector<Transform3D> &r_swaying) const;
	static AABB _rest_aabb(const Ref<Mesh> &p_mesh);
	static void _declare_near_poses(const Ref<Mesh> &p_mesh, const Color &p_custom);
	static void _declare_vertex_bound(const Ref<Mesh> &p_mesh);
	bool impostors_traced = false;
	double impostor_check = 0.0;
	// Live fires (WorldFire.burn_changed): checked twice a second; streamed tiles over the changed area are placed
	// again once no tile is being placed, a populated field populates again.
	mutable uint64_t burn_seen = 0; // WorldFire.get_burn_generation() the setup's burn grid holds
	mutable bool burn_follow = false; // A species reads burn ages.
	Rect2 burn_dirty;
	void _follow_burns(double p_delta);
	// Flood marks (WorldWater.high_water_at): a flood that peaks or ages moves the wrack. Checked every 2 s where a
	// species reads the marks: each streamed tile's marks on a 3 x 3 lattice, the peak to 5 cm and the age to 30 days;
	// a tile whose key changed is placed again like a burn's.
	bool flood_follow = false;
	int flood_tiles = 0; // Tiles placed again for a flood's marks (for tests).
	double flood_check = 0.0;
	// Hay meadows (GrassField3D.mown_days_at): the field's tall herbs are cut with the sward and grow back after
	// HAY_REGROW days; streamed tiles are placed again when a meadow's days change.
	static constexpr float HAY_REGROW = 28.0f;
	uint64_t hay_seen = 0;
	double hay_check = 0.0;
	void _follow_hay(double p_delta);
	uint64_t _flood_key(const Vector2i &p_tile, float p_ts) const;
	void _follow_floods(double p_delta);
	// Stand ages and disturbances (WorldStand.stand_changed): checked twice a second like burns; only tiles where a
	// species crosses its stand range are placed again (advance_years ages every stand without replacing them all).
	mutable uint64_t stand_seen = 0;
	bool _stream_change_waiting() const;
	mutable bool stand_follow = false;
	mutable bool strike_follow = false; // A species carries struck variants: strikes re-place their tiles.
	mutable bool browse_follow = false; // A species carries browsed variants: browse changes re-place their tiles.
	// Deferred tree variants (TreeGenerator.defer_variants, trees.md 5bc): grown when a burn, strike or browse disc first
	// lies over the field: in setup there and then; for a new burn, strike or disc on a worker, polled from process, the
	// stream starting again once they are in.
	bool _realize_variants(const PlaceSetup &p_setup, bool p_wait, LocalVector<int> *r_grown = nullptr);
	void _setup_species(PlaceSetup &r_setup, int s, const Ref<PlantSpecies> &p_sp, real_t pixel);
	bool variants_waiting = false;
	double variants_check = 0.0;
	static float _burn_recovery_of(const PlantSpecies *p_sp);
	static bool _graze_croppable(const PlantSpecies *p_sp);
	static int _deferred_kinds(const Ref<PlantSpecies> &p_sp) { return p_sp.is_valid() ? int(p_sp->get_meta(SNAME("tree_variants_deferred"), 0)) : 0; }
	void _read_browse(PlaceSetup &r_setup) const;
	double stand_check = 0.0;
	Rect2 stand_dirty;
	void _follow_stand(double p_delta);
	bool _path_traced() const;
	bool _rays_traced() const; // Path traced, or raster under the ray traced GI tier.
	void _update_impostors(bool p_traced);
	LocalVector<LocalVector<Vector3>> placements; // Per species, world positions.
	// Live-view match of the far plant colour (far_match_view; vegetation_far_match.cpp): plants
	// within their range darken the ground they stand on (their shadows, their shaded sides), which
	// the far colour that replaces them past the range does not carry. Reading the frame back, it
	// compares ground under plants with bare ground at the same distance, near (plants drawn) and
	// far (far colour), and scales the far colour's share (vegetation_far_shade) until the two agree.
	bool far_match_view = true;
	float far_shade = 1.0f;
	Ref<Image> far_image; // The far map as published (sqrt of premultiplied colour, cover).
	bool plant_color_registered = false;
	Rect2 far_image_rect;
	float far_image_range = 0.0f;
	int far_view_state = 0; // 0 idle, 1 waiting, 2 readback in flight.
	int far_view_wait = 0;
	int far_view_round = 0;
	int far_view_misses = 0;
	Vector3 far_view_camera = Vector3(1e30f, 0, 0);
	Vector2 far_view_size;
	PackedVector2Array far_view_px; // Groups of four: near plants, near bare, far plants, far bare.
	float far_view_ratio = 1.0f;
	float far_view_step_shade = 1.0f; // The shade before the last step, and the contrast then: a step that moves nothing (a ground without vegetation_far()) is undone.
	float far_view_step_ratio = 1.0f;
	float far_view_gain = 1.0f; // How the contrast follows the shade (contrast ~ shade^-gain), measured step to step.
	int far_view_groups = 0;
	static float far_shade_published;
	void _far_view_start(int p_wait);
	void _far_view_step();
	void _far_view_issue(RID p_viewport_texture);
	void _far_view_on_data(const PackedByteArray &p_data, int p_width, int p_height, int p_format);
	void _far_view_apply(float p_ratio, int p_groups);
	void _publish_far_shade();
	void _far_cover_sync();
	bool _far_view_active() const { return far_match_view && far_image.is_valid() && far_image_range > 0.0f; }
	// The plants' frontal area per square metre (Raupach's lambda) on a 1 m grid, for sand
	// sheltered from the wind (GroundSurface3D.wind_shelters); rebuilt on demand once plants change.
	static constexpr float SHELTER_CELL = 1.0f;
	LocalVector<Vector3> shelter_static; // populate()'s plants (x, z, area).
	mutable HashMap<Vector2i, float> shelter_grid;
	mutable bool shelter_dirty = true;
	void _build_shelter() const;
	int plant_count = 0;
	double populate_msec = 0.0;
	bool populate_queued = false;

	const Pattern &_get_pattern(float p_spacing, int p_species);
	void _clear_generated();
	void _on_map_bake_applying();
	void _on_map_climate_baked();
	void _on_map_baked();
	void _queued_populate();
	// The children that draw trees with trunks (tree_colliders), or whose mesh came after them, in the order they were
	// added: get_trunks_near() asks them alone, not the thousands of cells of grass and flowers.
	LocalVector<MultiMeshInstance3D *> trunk_cells;

protected:
	virtual void add_child_notify(Node *p_child) override;
	virtual void remove_child_notify(Node *p_child) override;
	void _notification(int p_what);
	static void _bind_methods();

public:
	int get_flood_replaced_tiles() const { return flood_tiles; }
	// The numbers the field reads from a plant mesh (far albedo, crown base, foot radius), worked out from the caller's
	// CPU copy of its surface arrays (none: read back once) and kept on the mesh as metadata, so the field never reads the mesh back.
	static void prime_mesh_stats(const Ref<Mesh> &p_mesh, const TypedArray<Array> &p_surface_arrays = TypedArray<Array>());
	// A texture made from p_image (an albedo a plant may carry) keeps what the field reads from it: its content key and
	// its mean colour where opaque, as metadata, so neither is read back from the GPU (and both travel with it through
	// the world cache).
	static void prime_texture_stats(const Ref<Texture2D> &p_texture, const Ref<Image> &p_image);
	static String get_floor_shader_code();
	// Scanned detail for the forest floor and its moss (docs/ideas/scan-textures.md): floor_scans.cfg beside the
	// ground scans, sections [leaves], [needles], [moss] (scan folder, tile metres). Each albedo's luminance over its mean,
	// mipmapped, into the forest_scan_* globals. Returns the scans loaded; warns when the folder is missing.
	static int load_floor_scans(const String &p_dir);
	static void free_floor_scans();
	// Game trails (vegetation_trails.cpp): a worn-path network (paths' Dictionaries) linking p_goals over the map.
	static Array make_game_trails(Node *p_data_map, const Rect2 &p_area, const PackedVector3Array &p_goals, const Dictionary &p_options = Dictionary());
	void set_forest_floor_enabled(bool p_enabled);
	bool is_forest_floor_enabled() const { return forest_floor_enabled; }
	void set_biome(const Ref<Biome> &p_biome);
	Ref<Biome> get_biome() const { return biome; }
	void set_data_map(const NodePath &p_path);
	NodePath get_data_map() const { return data_map; }
	void set_density_mask(const Ref<Texture2D> &p_mask) { density_mask = p_mask; }
	// Known plants (a PlantSurvey): placed as plants of their species at the next populate (or streamed tile).
	void set_plant_survey(const Ref<Resource> &p_survey);
	Ref<Resource> get_plant_survey() const { return plant_survey; }
	Ref<Texture2D> get_density_mask() const { return density_mask; }
	void notify_density_mask_changed(const Rect2 &p_area);
	void set_biome_map(const Ref<Texture2D> &p_map) { biome_map = p_map; }
	Ref<Texture2D> get_biome_map() const { return biome_map; }
	void set_biome_map_rect(const Rect2 &p_rect) { biome_map_rect = p_rect; }
	Rect2 get_biome_map_rect() const { return biome_map_rect; }
	void set_biome_channel(int p_channel) { biome_channel = CLAMP(p_channel, -1, 3); }
	int get_biome_channel() const { return biome_channel; }
	void notify_biome_map_changed(const Rect2 &p_area) { notify_density_mask_changed(p_area); }
	float get_biome_share_at(const Vector3 &p_position) const;
	void set_density_mask_rect(const Rect2 &p_rect) { density_mask_rect = p_rect; }
	Rect2 get_density_mask_rect() const { return density_mask_rect; }
	// Rocks on the ground, (x, ground y, z, radius at the soil): no plant grows inside one.
	void set_obstacles(const PackedVector4Array &p_obstacles);
	void set_paths(const Array &p_paths);
	Array get_paths() const { return paths; }
	float get_path_passes_at(const Vector3 &p_position) const { return path_grid.passes_at(Vector2(p_position.x, p_position.z)); }
	// The placed plants' frontal area index (m2 shown to the wind per m2 of ground) at a point, for
	// GroundSurface3D's sand shelter (its wind_shelters).
	float sample_lateral_cover(const Vector3 &p_position) const;
	PackedVector4Array get_obstacles() const { return obstacles; }
	void set_rock_field(const NodePath &p_path);
	NodePath get_rock_field() const { return rock_field; }
	void set_rock_obstacle_min(float p_size);
	float get_rock_obstacle_min() const { return rock_obstacle_min; }
	void set_climate_bare(bool p_on) { climate_bare = p_on; }
	void set_flower_drifts(bool p_on) { flower_drifts = p_on; }
	bool is_flower_drifts() const { return flower_drifts; }
	bool is_climate_bare() const { return climate_bare; }
	void set_rock_footprint_max(float p_radius);
	float get_rock_footprint_max() const { return rock_footprint_max; }
	int get_rock_chunk_count() const { return obstacle_grid.rocks.is_valid() ? obstacle_grid.rocks->get_chunk_count() : 0; }
	void set_stone_tops(const PackedVector4Array &p_tops);
	PackedVector4Array get_stone_tops() const { return stone_tops; }
	void set_stone_top_normals(const PackedVector3Array &p_normals);
	PackedVector3Array get_stone_top_normals() const { return stone_top_normals; }
	const VegetationObstacles &get_obstacle_grid() const { return obstacle_grid; }
	// Obstacles keep plants this far past their edge: a ground plant's stem off the rock's foot.
	static constexpr float OBSTACLE_MARGIN = 0.03f;
	static constexpr float STONE_TOP_OVERHANG = 0.015f; // How far a plant on a stone top may reach past its cap.
	static constexpr float STONE_TOP_LOW = 0.05f; // A stone top this high over the ground is as damp as it ...
	static constexpr float STONE_TOP_HIGH = 0.8f; // ... and this high, as dry as the open air.
	static constexpr float STONE_TOP_SHELTER_REACH = 2.0f; // How far taller stones shelter a stone top.
	static constexpr float STONE_TOP_DAMP_SPLIT = 0.45f; // A stone top this wet or more is damp (stone_top_damp).
	static constexpr float STONE_TOP_SINK = 0.003f; // Metres a plant on a stone top sits into it (the cap is not a true dome).
	// How far a ground plant's leaves may reach in over a rock's foot; a plant reaching farther is
	// made smaller and leans away from the rock, down to ROCK_FIT_MIN of its size, or not placed.
	static constexpr float ROCK_OVERHANG = 0.08f;
	static constexpr float CREVICE_OVERHANG = 0.1f; // More for crevice plants (PlantSpecies.stone_gap 1), arching over the stones.
	static constexpr float ROCK_FIT_MIN = 0.45f;
	static constexpr float ROCK_LEAN_DEG = 25.0f;
	void set_canopy_field(const NodePath &p_path) { canopy_field = p_path; }
	NodePath get_canopy_field() const { return canopy_field; }
	void set_litter_wind(const Vector2 &p_wind) { litter_wind = p_wind; }
	Vector2 get_litter_wind() const { return litter_wind; }
	void set_spring_pools(const NodePath &p_path);
	NodePath get_spring_pools() const { return spring_pools; }
	void set_weather_map(const NodePath &p_path) { weather_map = p_path; }
	NodePath get_weather_map() const { return weather_map; }
	void set_tile_size(float p_size);
	float get_tile_size() const { return tile_size; }
	void set_seed(int p_seed);
	int get_seed() const { return seed; }
	void set_editor_preview(bool p_enable);
	bool is_editor_preview() const { return editor_preview; }
	Callable get_populate_button();
	Callable get_clear_button();
	void set_populate_on_ready(bool p_enable);
	bool is_populate_on_ready() const { return populate_on_ready; }

	void set_cover_map_enabled(bool p_enable);
	bool is_cover_map_enabled() const { return cover_map_enabled; }
	void set_cover_grass(const NodePath &p_path);
	NodePath get_cover_grass() const { return cover_grass; }
	void set_cover_grass_layers(const TypedArray<NodePath> &p_paths);
	TypedArray<NodePath> get_cover_grass_layers() const { return cover_grass_layers; }
	void set_cover_cell(float p_cell) { cover_cell = CLAMP(p_cell, 0.5f, 64.0f); }
	void set_far_volume(bool p_on) { far_volume = p_on; }
	void set_bark_detail(bool p_enabled);
	bool is_bark_detail() const { return bark_detail; }
	Node *get_bark_detail_node() const;
	void set_far_match_view(bool p_enabled);
	bool is_far_match_view() const { return far_match_view; }
	float get_far_shade() const { return far_shade; }
	Dictionary get_far_match_stats() const;
	bool is_far_volume() const { return far_volume; }
	void set_far_volume_range(float p_range) {
		far_volume_range = MAX(p_range, 0.0f);
		far_leaf_meshes.clear(); // The drawn ones are held by their tiles.
	}
	float get_far_volume_range() const { return far_volume_range; }
	void set_detail_reach(bool p_enabled) { detail_reach = p_enabled; }
	bool get_detail_reach() const { return detail_reach; }
	void set_detail_pixels(float p_pixels) { detail_pixels = MAX(p_pixels, 0.25f); }
	float get_detail_pixels() const { return detail_pixels; }
	void set_detail_reference_height(int p_height) { detail_reference_height = MAX(p_height, 0); }
	int get_detail_reference_height() const { return detail_reference_height; }
	void set_detail_max_range(float p_range) { detail_max_range = MAX(p_range, 0.0f); }
	float get_detail_max_range() const { return detail_max_range; }
	// The range a species is drawn to: its visibility_range, or for a small species the pixel reach of its
	// detail_size when that is further (up to detail_max_range).
	float get_species_range(int p_species) const;
	void set_far_shell(bool p_on);
	bool is_far_shell() const { return far_shell; }
	void set_far_shell_range(float p_range) { far_shell_range = MAX(p_range, 0.0f); }
	float get_far_shell_range() const { return far_shell_range; }
	void set_far_shell_clumps(bool p_enabled);
	bool is_far_shell_clumps() const { return far_shell_clumps; }
	int get_far_shell_column_count() const { return far_shell_columns; }
	void set_far_reach(float p_reach) { far_reach = CLAMP(p_reach, 1.0f, 8.0f); }
	float get_far_reach() const { return far_reach; }
	// The share of a species' plants (by rank) kept p_distance from the camera (the plant shader's thinning).
	static float _far_keep(float p_range, float p_reach, float p_distance);
	void set_far_volume_cell(float p_cell) {
		far_volume_cell = CLAMP(p_cell, 0.05f, 4.0f);
		far_leaf_meshes.clear();
	}
	float get_far_volume_cell() const { return far_volume_cell; }
	float get_cover_cell() const { return cover_cell; }
	Ref<Texture2D> get_cover_texture() const { return cover_texture; }
	void set_canopy_map_enabled(bool p_enable);
	bool is_canopy_map_enabled() const { return canopy_map_enabled; }
	void set_canopy_cell(float p_cell) { canopy_cell = CLAMP(p_cell, 4.0f, 512.0f); }
	float get_canopy_cell() const { return canopy_cell; }
	Ref<Texture2D> get_canopy_texture() const { return canopy_texture; }
	Ref<Texture2D> get_canopy_color_texture() const { return canopy_color_texture; }
	Rect2 get_canopy_rect() const { return canopy_rect; }
	float get_tree_reach() const { return tree_reach; }
	void set_far_trees(bool p_on);
	bool is_far_trees() const { return far_trees; }
	void set_far_trees_range(float p_range);
	float get_far_trees_range() const { return far_trees_range; }
	int get_far_tree_count() const { return far_tree_count; }
	int get_far_tree_skyline_count() const { return far_tree_skyline_count; }
	// At a point: closure (0..1), height (m, the canopy's top over the ground), conifer (0..1), leaves (0..1, the
	// season's share of a full leaf crop on the crowns), color (linear, the crowns from above). Empty off the map.
	Dictionary get_canopy_at(const Vector3 &p_position) const;

	void set_streaming(bool p_enable);
	bool is_streaming() const { return streaming; }
	void set_stream_target(const NodePath &p_path) { stream_target = p_path; }
	NodePath get_stream_target() const { return stream_target; }
	void set_stream_radius(float p_radius) { stream_radius = MAX(p_radius, 1.0f); }
	float get_stream_radius() const { return stream_radius; }
	void set_stream_budget_msec(float p_msec) { stream_budget_msec = MAX(p_msec, 0.1f); }
	Dictionary get_stream_frame_stats() const;
	void set_draw_block_size(float p_size);
	float get_draw_block_size() const { return draw_block_size; }
	float get_stream_budget_msec() const { return stream_budget_msec; }
	void set_stream_maps_radius(float p_radius) { stream_maps_radius = MAX(p_radius, 8.0f); }
	float get_stream_maps_radius() const { return stream_maps_radius; }
	int get_stream_tile_count() const { return stream_tiles.size(); }
	TypedArray<Vector2i> get_stream_tiles() const;
	Dictionary get_stream_ground_stats() const;
	bool is_stream_idle() const { return stream_idle; }
	void set_still_shot(bool p_enabled) {
		still_shot = p_enabled;
		still_frozen = false;
	}
	bool is_still_shot() const { return still_shot; }
	bool is_still_frozen() const { return still_frozen; }
	Dictionary get_stream_stats();

	Error populate();
	void queue_populate();
	void clear();
	int get_plant_count() const { return plant_count; }
	int get_stream_pending() const;
	// Near cells the camera is close enough to that still wait for their near mesh (trees.md 8c/8g): a still waits for 0.
	int get_near_waiting() const { return lazy_near.is_empty() ? 0 : near_waiting; }
	double get_populate_time_msec() const { return populate_msec; }
	PackedVector3Array get_placements(int p_species) const;
	// The placed trees' trunks near a point (for close-up bark detail): their lowest few metres from each mesh's
	// tree_colliders, in world space.
	Array get_trunks_near(const Vector3 &p_center, float p_radius, float p_height = 4.0f) const;
	int get_deadwood_count() const;
	// The placed crowns over a world rect, 7 floats each: x, z, crown radius, top and crown base above the ground,
	// conifer (0 or 1), opacity. For fires (crown fire initiation).
	PackedFloat32Array get_crowns_in(const Rect2 &p_rect) const;
	Dictionary get_deadwood_at(const Vector3 &p_global_position, float p_reach = 0.0f, float p_min_radius = 0.0f) const;
	// Canopy shade at a point (0 open sky, 1 dense crown), from the canopy species placed so far.
	float get_shade_at(const Vector3 &p_global_position) const;
	// The placed crowns within p_radius: {position, preset, height, crown_base, crown_radius} each
	// (falling leaves). height and crown_base from the mesh's "crown" meta, else its AABB.
	Array get_crowns_near(const Vector3 &p_position, float p_radius) const;
	float get_light_at(const Vector3 &p_global_position) const;
	float get_stand_shade_at(const Vector3 &p_global_position) const;
	float get_sward_shade_at(const Vector3 &p_global_position) const;
	// The undergrowth's own litter under its stands (PlantSpecies.litter_color): rgb colour, a cover.
	Color get_sward_litter_at(const Vector3 &p_global_position) const;
	// The published vegetation_near_radius: the smallest stream radius of the streaming fields (0: none).
	static float get_near_radius() { return near_radius_published; }
	// What many sward_at() calls in a row share: the species that shade the sward or lay litter (read again after the
	// biome changes, so never kept past a frame) and, where site_read, the ground's fields at the point asked for.
	using SwardRead = VegetationSwardRead;
	void sward_begin(SwardRead &r_read) const;
	// Both at once: the shade returned, the litter in r_litter when given.
	float sward_at(const Vector3 &p_global_position, Color *r_litter, const SwardRead *p_read = nullptr) const;
	// sward_at()'s shade on a grid of p_side x p_side points p_step apart from p_origin on (x first, then z), in two
	// parts. sward_grid_begin(), main thread: the nodes and species it needs. sward_grid_run(), any thread: the shade.
	// The caller joins the run before one of the nodes leaves the tree or the map is baked again.
	using SwardGrid = VegetationSwardGrid;
	void sward_grid_begin(const Vector3 &p_origin, float p_step, int p_side, SwardGrid &r_grid) const;
	void sward_grid_run(SwardGrid &r_grid, LocalVector<float> &r_shade) const;

private:
	float _sward_point(const TerrainDataMap3D *p_map, const VegetationField3D *p_other, const Vector3 &p_pos, Color *r_litter, const SwardRead &p_read, const VegetationSwardGround *p_ground, uint32_t p_point) const;

public:
	float get_conifer_at(const Vector3 &p_global_position) const;
	// Leaf fall from the placed crowns, 0 to 1, with a drift past their edges (PlantSpecies.RULE_LITTER).
	static constexpr float LITTER_SPREAD = 6.0f; // Metres: the drift's e-folding distance past a crown's edge.
	float get_litter_at(const Vector3 &p_global_position) const;
	// The leaf drift there (PlantSpecies.RULE_LITTER_DRIFT), from this field's crowns, logs and rocks.
	float get_litter_drift_at(const Vector3 &p_global_position) const;
	float get_spring_wetness_at(const Vector3 &p_global_position) const { return springs_seen.at(Vector2(p_global_position.x, p_global_position.z)); }
	PackedVector4Array get_springs() const;
	void add_canopy_loss(const Vector2 &p_xz, float p_radius, float p_keep = 0.0f);
	// Plants taken away for good (a sod lip that broke off, a mown swath's cut plants): no plant of p_species (-1: any)
	// within p_radius of p_position's xz is placed again; the tiles there are placed again without them.
	void add_plant_removal(const Vector3 &p_position, float p_radius, int p_species = -1);
	PackedVector4Array get_plant_removals() const;
	void clear_plant_removals();
	// The drawn instances of p_species within p_radius of p_position (horizontal): one Dictionary each, "transform"
	// (global) and "mesh".
	Array get_instances_near(int p_species, const Vector3 &p_position, float p_radius) const;
	PackedVector4Array get_canopy_losses() const;
	void clear_canopy_losses() { canopy_losses.clear(); }
};
