/**************************************************************************/
/*  vegetation_field_3d.cpp                                               */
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

#include "vegetation_field_3d.h"

#include "fairy_rings.h"

#include "grass_field_3d.h"
#include "plant_generator.h"
#include "vegetation_detail.h"
#include "vegetation_light.h"
#include "vegetation_motion_bound.h"

// Rigged trees (TreeWind3D, from the trees work) when that class is in the module.
#include "tree_bark_detail.h"
#include "tree_generator.h"
#if __has_include("tree_wind_3d.h")
#include "tree_wind_3d.h"
#define VEGETATION_HAS_TREE_WIND
#endif

#include "core/config/engine.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/image.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/rw_lock.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/multimesh.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/scan_texture_limit.h"

#include "modules/terrain_deform/terrain_data_map_3d.h"
#include "modules/terrain_deform/world_progress.h"
#include "modules/weather/weather_map_3d.h"
#include "modules/weather/weather_sky_material.h"
#include "modules/world/world_contracts.h"
#include "plant_survey.h"

namespace {

float wrap_delta(float p_d, float p_size) {
	p_d = Math::abs(p_d);
	return MIN(p_d, p_size - p_d);
}

// Bridson (2007) Poisson-disk sampling on a torus of side p_size: no two points closer than
// p_r, also across the wrap, so the tile repeats without seams.
void poisson_torus(float p_size, float p_r, RandomPCG &p_rng, LocalVector<Vector2> &r_points) {
	const float cell = p_r / Math::SQRT2;
	const int n = MAX(1, int(Math::floor(p_size / cell)));
	const float cs = p_size / n; // Cells tile the torus exactly; cs <= r / sqrt(2) holds.
	LocalVector<int> grid;
	grid.resize(n * n);
	for (int i = 0; i < n * n; i++) {
		grid[i] = -1;
	}
	LocalVector<int> active;
	auto cell_of = [&](const Vector2 &p) -> Vector2i {
		return Vector2i(CLAMP(int(p.x / cs), 0, n - 1), CLAMP(int(p.y / cs), 0, n - 1));
	};
	auto fits = [&](const Vector2 &p) -> bool {
		const Vector2i c = cell_of(p);
		const int reach = int(Math::ceil(p_r / cs));
		for (int dz = -reach; dz <= reach; dz++) {
			for (int dx = -reach; dx <= reach; dx++) {
				const int gx = (c.x + dx + n * 4) % n;
				const int gz = (c.y + dz + n * 4) % n;
				const int idx = grid[gz * n + gx];
				if (idx < 0) {
					continue;
				}
				const Vector2 q = r_points[idx];
				const float ddx = wrap_delta(q.x - p.x, p_size);
				const float ddz = wrap_delta(q.y - p.y, p_size);
				if (ddx * ddx + ddz * ddz < p_r * p_r) {
					return false;
				}
			}
		}
		return true;
	};
	auto add = [&](const Vector2 &p) {
		const Vector2i c = cell_of(p);
		grid[c.y * n + c.x] = r_points.size();
		active.push_back(r_points.size());
		r_points.push_back(p);
	};
	const float draw_1 = p_rng.randf();
	const float draw_2 = p_rng.randf();
	add(Vector2(draw_2 * p_size, draw_1 * p_size));
	const int k = 30;
	while (!active.is_empty()) {
		const uint32_t ai = p_rng.rand(active.size());
		const Vector2 base = r_points[active[ai]];
		bool found = false;
		for (int t = 0; t < k; t++) {
			const float ang = p_rng.randf() * Math::TAU;
			const float rad = p_r * (1.0f + p_rng.randf());
			Vector2 p = base + Vector2(Math::cos(ang), Math::sin(ang)) * rad;
			p.x = Math::fposmod(float(p.x), p_size);
			p.y = Math::fposmod(float(p.y), p_size);
			if (grid[cell_of(p).y * n + cell_of(p).x] >= 0) {
				continue;
			}
			if (fits(p)) {
				add(p);
				found = true;
				break;
			}
		}
		if (!found) {
			active[ai] = active[active.size() - 1];
			active.resize(active.size() - 1);
		}
	}
}

uint32_t tile_hash(int p_x, int p_z, int p_seed, int p_species) {
	uint32_t h = hash_murmur3_one_32(uint32_t(p_x));
	h = hash_murmur3_one_32(uint32_t(p_z), h);
	h = hash_murmur3_one_32(uint32_t(p_seed), h);
	h = hash_murmur3_one_32(uint32_t(p_species), h);
	return hash_fmix32(h);
}

} // namespace

const VegetationField3D::Pattern &VegetationField3D::_get_pattern(float p_spacing, int p_species) {
	const uint64_t key = (uint64_t(hash_murmur3_one_float(p_spacing, hash_murmur3_one_float(tile_size, uint32_t(seed)))) << 32) | uint32_t(p_species);
	Pattern *existing = patterns.getptr(key);
	if (existing) {
		return *existing;
	}
	Pattern p;
	RandomPCG rng(uint64_t(seed) * 1000003ull + uint64_t(p_species) * 7919ull + 17ull);
	poisson_torus(tile_size, p_spacing, rng, p.points);
	const int count = p.points.size();
	// Random ranks: Bridson inserts points in a spatially coherent order, so the order is
	// shuffled before ranking or density would cut the pattern into patches.
	LocalVector<int> perm;
	perm.resize(count);
	for (int i = 0; i < count; i++) {
		perm[i] = i;
	}
	for (int i = count - 1; i > 0; i--) {
		SWAP(perm[i], perm[rng.rand(i + 1)]);
	}
	p.ranks.resize(count);
	p.randoms.resize(count);
	for (int i = 0; i < count; i++) {
		p.ranks[perm[i]] = (i + 0.5f) / count;
		p.randoms[i] = rng.randf();
	}
	patterns.insert(key, p);
	return patterns[key];
}

// Where streaming fields' placed plants end (vegetation_near_radius): past it only the ground
// shows them, through the terrain's far blend of the cover map, which a TerrainMaterial3D with
// far_start_from_vegetation starts before it. With several streaming fields (a forest out to
// 150 m, the floor and meadow plants to 80 m) the nearest end counts, so the blend has taken over
// before the first plants run out. A field takes its radius back (0) when it stops.
float VegetationField3D::near_radius_published = 0.0f;

// The drawn ground's height over the heightfield at p's xz (Landscape3D's bank and cliff relief, WorldGround.relief_at):
// 0 with no relief producer or out of its reach.
static float _relief_y(const Vector3 &p_at) {
	const float r = WorldContracts::ground()->relief_at(p_at).x;
	return Math::is_finite(r) ? r : 0.0f;
}

// A plant's mesh cut off at p_height (a mown meadow's stubble): every triangle clipped to the part below the plane
// (Sutherland-Hodgman against y = p_height), the attributes interpolated along the cut edges; the cut stalks keep
// their materials. LODs and the card ranks (CUSTOM0) are dropped: a few stalks need neither.
static Ref<ArrayMesh> _cut_mesh(const Ref<Mesh> &p_mesh, float p_height) {
	Ref<ArrayMesh> out;
	out.instantiate();
	if (p_mesh.is_null()) {
		return out;
	}
	TypedArray<Array> cut_arrays;
	for (int si = 0; si < p_mesh->get_surface_count(); si++) {
		const Array a = p_mesh->surface_get_arrays(si);
		const PackedVector3Array vin = a[Mesh::ARRAY_VERTEX];
		if (vin.is_empty()) {
			continue;
		}
		const PackedVector3Array nin = a[Mesh::ARRAY_NORMAL];
		const PackedFloat32Array tin = a[Mesh::ARRAY_TANGENT];
		const PackedColorArray cin = a[Mesh::ARRAY_COLOR];
		const PackedVector2Array uin = a[Mesh::ARRAY_TEX_UV];
		const PackedVector2Array u2in = a[Mesh::ARRAY_TEX_UV2];
		PackedInt32Array idx = a[Mesh::ARRAY_INDEX];
		if (idx.is_empty()) {
			idx.resize(vin.size());
			for (int i = 0; i < vin.size(); i++) {
				idx.set(i, i);
			}
		}
		struct V {
			Vector3 p, n;
			float t[4] = { 1, 0, 0, 1 };
			Color c;
			Vector2 uv, uv2;
		};
		auto get = [&](int i) {
			V v;
			v.p = vin[i];
			v.n = i < nin.size() ? nin[i] : Vector3(0, 1, 0);
			if (tin.size() >= (i + 1) * 4) {
				for (int k = 0; k < 4; k++) {
					v.t[k] = tin[i * 4 + k];
				}
			}
			v.c = i < cin.size() ? cin[i] : Color(1, 1, 1);
			v.uv = i < uin.size() ? uin[i] : Vector2();
			v.uv2 = i < u2in.size() ? u2in[i] : Vector2();
			return v;
		};
		auto mix = [](const V &p_a, const V &p_b, float p_t) {
			V v;
			v.p = p_a.p.lerp(p_b.p, p_t);
			v.n = p_a.n.lerp(p_b.n, p_t).normalized();
			for (int k = 0; k < 4; k++) {
				v.t[k] = Math::lerp(p_a.t[k], p_b.t[k], p_t);
			}
			v.c = p_a.c.lerp(p_b.c, p_t);
			v.uv = p_a.uv.lerp(p_b.uv, p_t);
			v.uv2 = p_a.uv2.lerp(p_b.uv2, p_t);
			return v;
		};
		LocalVector<V> verts;
		for (int i = 0; i + 2 < idx.size(); i += 3) {
			const V tri[3] = { get(idx[i]), get(idx[i + 1]), get(idx[i + 2]) };
			V poly[4];
			int n = 0;
			for (int k = 0; k < 3; k++) {
				const V &cur = tri[k];
				const V &nxt = tri[(k + 1) % 3];
				const bool in_c = cur.p.y <= p_height;
				const bool in_n = nxt.p.y <= p_height;
				if (in_c) {
					poly[n++] = cur;
				}
				if (in_c != in_n) {
					poly[n++] = mix(cur, nxt, (p_height - cur.p.y) / (nxt.p.y - cur.p.y));
				}
			}
			for (int k = 1; k + 1 < n; k++) {
				verts.push_back(poly[0]);
				verts.push_back(poly[k]);
				verts.push_back(poly[k + 1]);
			}
		}
		if (verts.is_empty()) {
			continue;
		}
		PackedVector3Array vo, no;
		PackedFloat32Array to;
		PackedColorArray co;
		PackedVector2Array uo, u2o;
		for (const V &v : verts) {
			vo.push_back(v.p);
			no.push_back(v.n);
			for (int k = 0; k < 4; k++) {
				to.push_back(v.t[k]);
			}
			co.push_back(v.c);
			uo.push_back(v.uv);
			u2o.push_back(v.uv2);
		}
		Array arr;
		arr.resize(Mesh::ARRAY_MAX);
		arr[Mesh::ARRAY_VERTEX] = vo;
		arr[Mesh::ARRAY_NORMAL] = no;
		if (!tin.is_empty()) {
			arr[Mesh::ARRAY_TANGENT] = to;
		}
		if (!cin.is_empty()) {
			arr[Mesh::ARRAY_COLOR] = co;
		}
		if (!uin.is_empty()) {
			arr[Mesh::ARRAY_TEX_UV] = uo;
		}
		if (!u2in.is_empty()) {
			arr[Mesh::ARRAY_TEX_UV2] = u2o;
		}
		out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arr);
		out->surface_set_material(out->get_surface_count() - 1, p_mesh->surface_get_material(si));
		cut_arrays.push_back(arr);
	}
	PlantGenerator::prime_sway(out, &cut_arrays);
	return out;
}

// The top edge of a steep drop in the drawn ground (heightfield plus relief) within 1 m of p_xz (RULE_BANK_EDGE):
// along each of 16 directions from a point not on a face itself, the first 5 cm step steeper than 45 degrees, and how
// far the ground falls over the 0.6 m past it. Returns the largest fall (m, 0 with no edge near); r_dir the way it falls, r_ahead the edge's distance;
// r_face (if given) the face's angle that way (radians from level: its fall over its run while steeper than 35 degrees, up to 1.5 m).
// How far under a water surface a dry-rooted plant's ground may lie and still be ground (m): the data map's ground
// beside a stream is its cells' mean, a little above or below the true bank.
static constexpr float DRY_ROOT_MARGIN = 0.5f;

// Open water within p_radius of a dry root at p_xz (ground p_y): six points on the circle, each against the water's own
// surface (WorldWater), so a stream narrower than the data map's cells is still seen. Water lower than the root by more
// than the radius (a bank steeper than 45 degrees, or the sea far under an upland) is not counted.
static bool _water_within(const Vector2 &p_xz, float p_y, float p_radius) {
	const WorldWater *water = WorldContracts::water();
	for (int i = 0; i < 6; i++) {
		const float a = float(i) * (Math::TAU / 6.0f);
		const Vector2 q = p_xz + Vector2(Math::cos(a), Math::sin(a)) * p_radius;
		if (water->height_at(Vector3(q.x, p_y, q.y)) > p_y - DRY_ROOT_MARGIN - p_radius) {
			return true;
		}
	}
	return false;
}

static float _bank_edge(const TerrainDataMap3D *p_map, const Vector2 &p_xz, Vector2 &r_dir, float &r_ahead, float *r_face = nullptr) {
	auto h = [&](const Vector2 &q) {
		const Vector3 p(q.x, 0.0f, q.y);
		return p_map->get_height_at(p) + _relief_y(p);
	};
	const float step = 0.05f;
	float best = 0.0f;
	r_dir = Vector2();
	r_ahead = 0.0f;
	for (int k = 0; k < 16; k++) {
		const float a = Math::TAU * k / 16.0f;
		const Vector2 d(Math::cos(a), Math::sin(a));
		float prev = h(p_xz);
		if (h(p_xz - d * step) - prev > step * 0.7f) {
			continue; // On the face already (steeper than 35 degrees behind): not the top.
		}
		for (int i = 1; i <= 20; i++) {
			const Vector2 q = p_xz + d * (step * i);
			const float hq = h(q);
			if (prev - hq > step) { // Past 45 degrees: the edge.
				const float e = step * (i - 1);
				const float drop = h(p_xz + d * e) - h(p_xz + d * (e + 0.6f));
				if (drop > best) {
					best = drop;
					r_dir = d;
					r_ahead = e;
				}
				break;
			}
			prev = hq;
		}
	}
	if (r_face && best > 0.0f) {
		// The 16 directions are 22.5 degrees apart: the steepest of the found one and its two neighbours, so a face
		// met at an angle does not read as a gentler one.
		const Vector2 top = p_xz + r_dir * r_ahead;
		const float h0 = h(top);
		*r_face = float(Math::PI * 0.25);
		for (int k = -1; k <= 1; k++) {
			const Vector2 d = r_dir.rotated(float(k) * float(Math::TAU / 16.0));
			float hp = h0;
			int n = 0;
			for (int i = 1; i <= 30; i++) {
				const float hq = h(top + d * (step * i));
				if (hp - hq < step * 0.7f) {
					break;
				}
				hp = hq;
				n = i;
			}
			if (n > 0) {
				*r_face = MAX(*r_face, float(Math::atan2(h0 - hp, step * n)));
			}
		}
	}
	return best;
}

static HashMap<ObjectID, float> &_near_radii() {
	static HashMap<ObjectID, float> radii;
	return radii;
}

void VegetationField3D::_publish_near_radius(float p_radius) {
	HashMap<ObjectID, float> &radii = _near_radii();
	const ObjectID id = get_instance_id();
	if (p_radius > 0.0f) {
		const float *had = radii.getptr(id);
		if (had && *had == p_radius) {
			return;
		}
		radii[id] = p_radius;
	} else if (!radii.erase(id)) {
		return;
	}
	float r = 0.0f;
	for (const KeyValue<ObjectID, float> &kv : radii) {
		r = r > 0.0f ? MIN(r, kv.value) : kv.value;
	}
	print_verbose(vformat("VegetationField3D \"%s\": stream radius %.1f m %s; vegetation_near_radius %.1f m.", get_name(), p_radius, p_radius > 0.0f ? "published" : "withdrawn", r));
	if (r == near_radius_published) {
		return;
	}
	near_radius_published = r;
	RenderingServer::get_singleton()->global_shader_parameter_set("vegetation_near_radius", r);
}

void VegetationField3D::_clear_generated() {
	_publish_near_radius(0.0f);
	_stream_clear();
	{
		RWLockWrite guard(crown_lock);
		crowns.clear();
		crown_grid.clear();
		max_crown_radius = 0.0f;
		deadwood.clear();
		deadwood_grid.clear();
		deadwood_max_radius = 0.0f;
	}
	for (MultiMeshInstance3D *mmi : generated) {
		if (mmi->get_parent()) {
			mmi->get_parent()->remove_child(mmi);
		}
		memdelete(mmi);
	}
	generated.clear();
	placed_setup = PlaceSetup();
	placed_setup_valid = false;
	for (KeyValue<uint64_t, LazyNear> &kv : lazy_near) {
		kv.value.far = nullptr;
		_lazy_near_free(kv.value);
	}
	lazy_near.clear();
	has_near_swap = false;
	impostor_cells.clear();
	impostor_meshes.clear();
	set_process_internal(false);
	placements.clear();
	shelter_static.clear();
	shelter_dirty = true;
	far_image.unref();
	far_view_state = 0;
	far_view_round = 0;
	plant_count = 0;
}

void VegetationField3D::clear() {
	_clear_generated();
	_report_stand_disturbances(true);
}

// A placed disturbed stand (TreeGenerator's windthrow and beetle stands: species meta "stand_disturbance" =
// Vector2(WorldStand kind, years ago)) reports its patches to the stand-age map (WorldStand.add_disturbance;
// docs/ideas/world-contracts.md Stand, trees.md 5aq), so the vegetation and successions placed there see them:
// each 30 m cell holding at least three of its legacy plants (Senf and Seidl 2021 grade disturbance on 30 m cells)
// becomes a disc centred on them. The previous report is taken back first. Streaming fields place no fixed stand
// and report nothing.
void VegetationField3D::_report_stand_disturbances(bool p_clear_only) {
	WorldContracts *wc = WorldContracts::get_singleton();
	Ref<WorldStand> stand = wc ? wc->get_stand() : Ref<WorldStand>();
	if (stand.is_null()) {
		stand_disturbances.clear();
		stand_disturbance_discs.clear();
		stand_disturbance_years.clear();
		return;
	}
	// Discs as (x, z, radius, kind) and years; a populate that places the same ones changes nothing on the map, so
	// two fields reading the stand rules do not wake each other with identical re-reports.
	LocalVector<Vector4> discs;
	LocalVector<float> years;
	if (!p_clear_only && !streaming && biome.is_valid()) {
		_stand_discs(discs, years);
	}
	if (discs.size() == stand_disturbance_discs.size() && discs.size() == stand_disturbances.size()) {
		bool same = true;
		for (uint32_t i = 0; i < discs.size() && same; i++) {
			same = discs[i].is_equal_approx(stand_disturbance_discs[i]) && Math::is_equal_approx(years[i], stand_disturbance_years[i]);
		}
		if (same) {
			return;
		}
	}
	for (int id : stand_disturbances) {
		stand->remove_disturbance(id);
	}
	stand_disturbances.clear();
	for (uint32_t i = 0; i < discs.size(); i++) {
		stand_disturbances.push_back(stand->add_disturbance(Vector3(discs[i].x, 0.0f, discs[i].y), discs[i].z, int(discs[i].w), years[i]));
	}
	stand_disturbance_discs = discs;
	stand_disturbance_years = years;
}

void VegetationField3D::_stand_discs(LocalVector<Vector4> &r_discs, LocalVector<float> &r_years) const {
	constexpr float CELL = 30.0f;
	struct Cell {
		int n = 0;
		Vector2 sum;
		float years = 1e9f; // The youngest kill in the cell, as the map's youngest event wins.
		LocalVector<Vector2> points;
	};
	HashMap<Vector2i, Cell> cells[8];
	const TypedArray<PlantSpecies> list = biome->get_species();
	for (int s = 0; s < list.size() && s < int(placements.size()); s++) {
		const Ref<PlantSpecies> sp = list[s];
		if (sp.is_null() || !sp->has_meta(SNAME("stand_disturbance"))) {
			continue;
		}
		const Vector2 kd = sp->get_meta(SNAME("stand_disturbance"));
		const int kind = int(kd.x);
		// Fire, wind, beetle, avalanche, ice storm: the stands' own kills. A beaver meadow is the dam's to report and
		// boar rooting the ground's.
		if (kind < 1 || kind > 7 || kind == 4 || kind == 5) {
			continue;
		}
		for (const Vector3 &p : placements[s]) {
			Cell &c = cells[kind][Vector2i(Math::floor(p.x / CELL), Math::floor(p.z / CELL))];
			c.n++;
			c.sum += Vector2(p.x, p.z);
			c.years = MIN(c.years, kd.y);
			c.points.push_back(Vector2(p.x, p.z));
		}
	}
	for (int kind = 1; kind < 8; kind++) {
		for (const KeyValue<Vector2i, Cell> &kv : cells[kind]) {
			if (kv.value.n < 3) {
				continue;
			}
			// The disc reaches the cell's farthest legacy plant (a crown's width more), no wider than the cell.
			const Vector2 c = kv.value.sum / float(kv.value.n);
			float reach = 0.0f;
			for (const Vector2 &q : kv.value.points) {
				reach = MAX(reach, c.distance_to(q));
			}
			r_discs.push_back(Vector4(c.x, c.y, MIN(reach + 3.0f, CELL * 0.75f), float(kind)));
			r_years.push_back(kv.value.years);
		}
	}
}

float VegetationLight::sun_mean(const TerrainDataMap3D *p_map) {
	if (!p_map || !p_map->has_climate()) {
		return 0.0f;
	}
	const Rect2 r = p_map->get_map_rect();
	double sum = 0.0;
	for (int z = 0; z < 16; z++) {
		for (int x = 0; x < 16; x++) {
			sum += p_map->get_shortwave_at(Vector3(r.position.x + (x + 0.5f) * r.size.x / 16.0f, 0.0f, r.position.y + (z + 0.5f) * r.size.y / 16.0f));
		}
	}
	return float(sum / 256.0);
}

float VegetationLight::exposure(const TerrainDataMap3D *p_map, float p_sun_mean, float p_x, float p_z) {
	if (p_sun_mean <= 0.0f) {
		return 1.0f;
	}
	return CLAMP(p_map->get_shortwave_at(Vector3(p_x, 0.0f, p_z)) / p_sun_mean, 0.3f, 1.5f);
}

// Everything placement needs, read on the main thread so tiles can be placed on workers.
// The geology's loose sand (TerrainGenerator3D::get_geology_image(), R below 0) on its grid over
// the generator's world rect.
void VegetationField3D::_read_sand(const TerrainGenerator3D *p_gen, PlaceSetup &r_setup) {
	r_setup.sand.clear();
	r_setup.sand_nx = 0;
	r_setup.sand_ny = 0;
	if (!p_gen) {
		return;
	}
	const Ref<Image> img = p_gen->get_geology_image();
	if (img.is_null() || img->get_width() < 2 || img->get_height() < 2 || img->get_format() != Image::FORMAT_RGBAF) {
		return;
	}
	const int w = img->get_width(), h = img->get_height();
	const float *src = reinterpret_cast<const float *>(img->get_data().ptr());
	bool any = false;
	r_setup.sand.resize(w * h);
	for (int i = 0; i < w * h; i++) {
		const float s = MAX(-src[i * 4], 0.0f);
		r_setup.sand[i] = s;
		any = any || s > 0.0f;
	}
	if (!any) {
		r_setup.sand.clear();
		return;
	}
	r_setup.sand_nx = w;
	r_setup.sand_ny = h;
	r_setup.sand_rect = p_gen->get_world_rect();
}

// How much the desert sand moves (docs/ideas/vegetation.md, "Arid ground"): crests and upper flanks every windy
// day, the plinths less, the interdune corridors under thin sand not at all (Tsoar 2005). From the sand sea's depth
// on its own grid: its place between the local low and high over about half a crest spacing (crests come some 25
// cells apart), and 0 under thin sand. Slip faces are raised at placement from the ground's slope.
void VegetationField3D::_read_sand_mobility(const TerrainGenerator3D *p_gen, PlaceSetup &r_setup) {
	r_setup.mobility.clear();
	r_setup.sea_depth.clear();
	r_setup.mobility_nx = 0;
	r_setup.mobility_ny = 0;
	if (!p_gen || !p_gen->get_sand_sea_rect().has_area()) {
		return;
	}
	const Rect2 rect = p_gen->get_sand_sea_rect();
	const float cell = MAX(float(p_gen->get_sand_sea_scale()), 1.0f);
	const int nx = CLAMP(int(Math::ceil(rect.size.x / cell)) + 1, 2, 2048);
	const int ny = CLAMP(int(Math::ceil(rect.size.y / cell)) + 1, 2, 2048);
	LocalVector<float> depth;
	depth.resize(nx * ny);
	bool any = false;
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const float d = float(p_gen->get_sand_sea_height(Vector3(rect.position.x + rect.size.x * x / (nx - 1), 0.0f, rect.position.y + rect.size.y * z / (ny - 1))));
			depth[z * nx + x] = d;
			any = any || d > 0.05f;
		}
	}
	if (!any) {
		return;
	}
	// Local low and high: separable sliding windows.
	const int r = 12;
	LocalVector<float> lo_x, hi_x, lo, hi;
	lo_x.resize(nx * ny);
	hi_x.resize(nx * ny);
	lo.resize(nx * ny);
	hi.resize(nx * ny);
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			float a = 1e9f, b = -1e9f;
			for (int k = MAX(x - r, 0); k <= MIN(x + r, nx - 1); k++) {
				a = MIN(a, depth[z * nx + k]);
				b = MAX(b, depth[z * nx + k]);
			}
			lo_x[z * nx + x] = a;
			hi_x[z * nx + x] = b;
		}
	}
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			float a = 1e9f, b = -1e9f;
			for (int k = MAX(z - r, 0); k <= MIN(z + r, ny - 1); k++) {
				a = MIN(a, lo_x[k * nx + x]);
				b = MAX(b, hi_x[k * nx + x]);
			}
			lo[z * nx + x] = a;
			hi[z * nx + x] = b;
		}
	}
	r_setup.mobility.resize(nx * ny);
	for (int i = 0; i < nx * ny; i++) {
		const float d = depth[i];
		if (d < 0.05f) {
			r_setup.mobility[i] = -1.0f;
			continue;
		}
		const float place = (d - lo[i]) / (hi[i] - lo[i] + 0.3f);
		const float m = Math::smoothstep(0.3f, 0.85f, place) * Math::smoothstep(0.2f, 0.6f, d);
		r_setup.mobility[i] = m;
	}
	r_setup.mobility_nx = nx;
	r_setup.mobility_ny = ny;
	r_setup.mobility_rect = rect;
	r_setup.sea_depth = depth;
}

// A felled crown or snapped stem (TreeWind3D: storms, avalanches) keeps only p_keep of its leaf area: every crown
// centred within p_radius of p_xz. Leaf area scales, so opacity = 1 - (1 - opacity)^keep (Beer's law, as the
// canopy map's LAI = -2 ln(1 - opacity)).
void VegetationField3D::_apply_canopy_losses(LocalVector<Crown> &r_crowns, const LocalVector<Vector4> &p_losses, int p_from) {
	for (uint32_t i = p_from; i < p_losses.size(); i++) {
		const Vector4 &l = p_losses[i];
		const Vector2 c(l.x, l.y);
		const float keep = CLAMP(l.w, 0.0f, 1.0f);
		for (Crown &cr : r_crowns) {
			if (cr.xz.distance_squared_to(c) < l.z * l.z) {
				cr.opacity = keep <= 0.0f ? 0.0f : 1.0f - Math::pow(MAX(1.0f - cr.opacity, 1e-4f), keep);
			}
		}
	}
}

void VegetationField3D::add_canopy_loss(const Vector2 &p_xz, float p_radius, float p_keep) {
	ERR_FAIL_COND(p_radius <= 0.0f);
	canopy_losses.push_back(Vector4(p_xz.x, p_xz.y, p_radius, CLAMP(p_keep, 0.0f, 1.0f)));
	// The crowns already placed: get_shade_at() and the plants under them see the gap now; the canopy map at
	// its next repaint (the caller cuts the live map itself).
	RWLockWrite guard(crown_lock);
	_apply_canopy_losses(crowns, canopy_losses, canopy_losses.size() - 1);
}

void VegetationField3D::add_plant_removal(const Vector3 &p_position, float p_radius, int p_species) {
	ERR_FAIL_COND(p_radius <= 0.0f);
	plant_removals.push_back(Vector4(p_position.x, p_position.z, p_radius, float(MAX(p_species, -1))));
	const Rect2 area(p_position.x - p_radius, p_position.z - p_radius, 2.0f * p_radius, 2.0f * p_radius);
	if (streaming) {
		if (stream_setup_valid) {
			removal_dirty = removal_dirty.has_area() ? removal_dirty.merge(area) : area;
		}
	} else if (plant_count > 0) {
		queue_populate();
	}
}

PackedVector4Array VegetationField3D::get_plant_removals() const {
	PackedVector4Array out;
	for (const Vector4 &r : plant_removals) {
		out.push_back(r);
	}
	return out;
}

void VegetationField3D::clear_plant_removals() {
	if (plant_removals.is_empty()) {
		return;
	}
	plant_removals.clear();
	if (streaming) {
		if (stream_setup_valid) {
			removal_dirty = stream_setup.rect;
		}
	} else if (plant_count > 0) {
		queue_populate();
	}
}

Array VegetationField3D::get_instances_near(int p_species, const Vector3 &p_position, float p_radius) const {
	Array out;
	if (biome.is_null() || p_species < 0 || p_species >= biome->get_species().size()) {
		return out;
	}
	const Ref<PlantSpecies> sp = biome->get_species()[p_species];
	if (sp.is_null()) {
		return out;
	}
	const TypedArray<Mesh> meshes = sp->get_meshes();
	const Vector2 c(p_position.x, p_position.z);
	const float r2 = p_radius * p_radius;
	for (int i = 0; i < get_child_count(true); i++) {
		const MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(get_child(i, true));
		if (!mmi || !mmi->is_visible() || mmi->get_multimesh().is_null()) {
			continue;
		}
		const Ref<MultiMesh> mm = mmi->get_multimesh();
		const Ref<Mesh> mesh = mm->get_mesh();
		// A hay meadow's cut stalks (meta hay_cut_of: the mesh they were cut from) count as the species' too.
		if (mesh.is_null() || !(meshes.has(mesh) || (mesh->has_meta(SNAME("hay_cut_of")) && meshes.has(mesh->get_meta(SNAME("hay_cut_of")))))) {
			continue;
		}
		const Transform3D xf = mmi->get_global_transform();
		LocalVector<Transform3D> block_xforms;
		LocalVector<Color> block_customs;
		const bool block = _draw_block_records(mmi, block_xforms, block_customs);
		LocalVector<Transform3D> swaying;
		const LocalVector<Transform3D> &records = block ? block_xforms : _cell_transforms(mm, swaying);
		const int visible = block ? -1 : mm->get_visible_instance_count();
		const int n = visible >= 0 ? MIN(visible, int(records.size())) : int(records.size());
		for (int k = 0; k < n; k++) {
			const Transform3D t = xf * records[k];
			if (Vector2(t.origin.x, t.origin.z).distance_squared_to(c) > r2) {
				continue;
			}
			Dictionary d;
			d["transform"] = t;
			d["mesh"] = mesh;
			out.push_back(d);
		}
	}
	return out;
}

PackedVector4Array VegetationField3D::get_canopy_losses() const {
	PackedVector4Array out;
	for (const Vector4 &l : canopy_losses) {
		out.push_back(l);
	}
	return out;
}

void VegetationField3D::set_spring_pools(const NodePath &p_path) {
	if (spring_pools == p_path) {
		return;
	}
	spring_pools = p_path;
	if (streaming) {
		_stream_clear(); // Placed again round the new pools.
	}
}

// Signed distance (m) to the nearest pool shore, negative inside a pool; p_reach past every pool's bounds.
float VegetationField3D::PlaceSetup::pool_distance(const Vector2 &p_xz, float p_reach) const {
	float best = p_reach;
	for (uint32_t k = 0; k < pools.size(); k++) {
		if (!pool_bounds[k].grow(p_reach).has_point(p_xz)) {
			continue;
		}
		const PackedVector2Array &o = pools[k];
		const int n = o.size();
		float d2 = 1e30f;
		bool inside = false;
		for (int i = 0, j = n - 1; i < n; j = i++) {
			const Vector2 a = o[j];
			const Vector2 b = o[i];
			const Vector2 ab = b - a;
			const float t = CLAMP((p_xz - a).dot(ab) / MAX(ab.length_squared(), 1e-12f), 0.0f, 1.0f);
			d2 = MIN(d2, p_xz.distance_squared_to(a + ab * t));
			if ((a.y > p_xz.y) != (b.y > p_xz.y) && p_xz.x < a.x + (p_xz.y - a.y) * ab.x / ab.y) {
				inside = !inside;
			}
		}
		const float d = inside ? -Math::sqrt(d2) : Math::sqrt(d2);
		if (inside) {
			return d; // Pools do not overlap.
		}
		best = MIN(best, d);
	}
	return best;
}

PackedVector4Array VegetationField3D::get_springs() const {
	PackedVector4Array out;
	for (uint32_t i = 0; i < springs_seen.springs.size(); i++) {
		const Vector3 &p = springs_seen.springs[i];
		out.push_back(Vector4(p.x, p.y, p.z, springs_seen.discharge[i]));
	}
	return out;
}

float VegetationField3D::PlaceSetup::sea_depth_at(const Vector2 &p_xz) const {
	if (sea_depth.is_empty()) {
		return 0.0f;
	}
	const float gx = (p_xz.x - mobility_rect.position.x) / mobility_rect.size.x * (mobility_nx - 1);
	const float gz = (p_xz.y - mobility_rect.position.y) / mobility_rect.size.y * (mobility_ny - 1);
	if (gx < 0.0f || gz < 0.0f || gx > mobility_nx - 1 || gz > mobility_ny - 1) {
		return 0.0f;
	}
	const int ix = MIN(int(gx), mobility_nx - 2), iz = MIN(int(gz), mobility_ny - 2);
	const float fx = gx - ix, fz = gz - iz;
	const float *r0 = &sea_depth[iz * mobility_nx + ix];
	const float *r1 = r0 + mobility_nx;
	return Math::lerp(Math::lerp(r0[0], r0[1], fx), Math::lerp(r1[0], r1[1], fx), fz);
}

// Years a species takes to grow back over burnt ground: its own PlantSpecies.burn_recovery when set; else its preset's
// (PlantGenerator.get_burn_recovery, from the species' plant_preset meta or its first mesh's preset meta, as hand-built
// species carry it); else, for any other mesh of the plant shader without a canopy, the herbs' 1.5 years. Fire reaches
// every plant: a species is blind to it only when its preset says so (water plants, the burn presets themselves).
// Grazed pasture (docs/ideas/vegetation.md, "Grazing roughs and dung"): stock bite the herbs and flowering grasses down
// to the sward, so a grazed pasture hardly flowers (Rook et al. 2004), but leave the plants they refuse: docks,
// nettles and thistles, and what the grazing set itself places (the roughs, dung and the weeds of enriched spots).
bool VegetationField3D::_graze_croppable(const PlantSpecies *p_sp) {
	if (!p_sp || p_sp->get_canopy_radius() > 0.0f || p_sp->has_meta(SNAME("grazing"))) {
		return false;
	}
	const int preset = int(p_sp->get_meta(SNAME("plant_preset"), -1));
	if (preset == PlantGenerator::PRESET_DOCK || preset == PlantGenerator::PRESET_NETTLE || preset == PlantGenerator::PRESET_THISTLE) {
		return false;
	}
	const TypedArray<Mesh> ms = p_sp->get_meshes();
	const Ref<Mesh> m0 = ms.is_empty() ? Ref<Mesh>() : Ref<Mesh>(ms[0]);
	return preset >= 0 ? !PlantGenerator::is_ground_feature(preset) : (m0.is_valid() && PlantGenerator::is_plant_mesh(m0));
}

float VegetationField3D::_burn_recovery_of(const PlantSpecies *p_sp) {
	if (!p_sp) {
		return 0.0f;
	}
	if (p_sp->get_burn_recovery() > 0.0f || p_sp->get_canopy_radius() > 0.0f) {
		return p_sp->get_burn_recovery(); // Trees: their fire variants (TreeGenerator.fire_years), not this.
	}
	int preset = int(p_sp->get_meta(SNAME("plant_preset"), -1));
	const TypedArray<Mesh> ms = p_sp->get_meshes();
	const Ref<Mesh> m0 = ms.is_empty() ? Ref<Mesh>() : Ref<Mesh>(ms[0]);
	if (preset < 0 && m0.is_valid()) {
		preset = int(m0->get_meta(SNAME("plant_preset"), m0->get_meta(SNAME("preset"), -1)));
	}
	if (preset >= 0 && preset < PlantGenerator::PRESET_MAX) {
		return PlantGenerator::get_burn_recovery(PlantGenerator::Preset(preset));
	}
	if (PlantGenerator::is_plant_mesh(m0)) {
		return 1.5f;
	}
	return 0.0f;
}

// Burnt ground (docs/ideas/vegetation.md, "Burnt ground and regrowth"): the fire contract's years since the ground last
// burnt, sampled once per setup on a grid of 2 m or more over the map (at most 512 a side). Regrowth takes seasons, so
// a fire burning now shows once the field places again.
void VegetationField3D::_read_burn_age(PlaceSetup &r_setup) const {
	r_setup.burn.clear();
	r_setup.burn_nx = 0;
	r_setup.burn_ny = 0;
	const WorldFire *fire = WorldContracts::fire();
	if (fire) {
		burn_seen = fire->get_burn_generation();
	}
	bool wanted = false;
	if (biome.is_valid()) {
		const TypedArray<PlantSpecies> list = biome->get_species();
		for (int i = 0; i < list.size() && !wanted; i++) {
			const Ref<PlantSpecies> sp = list[i];
			wanted = sp.is_valid() && (sp->uses_burn_age() || _burn_recovery_of(sp.ptr()) > 0.0f || (_deferred_kinds(sp) & 1));
			const TypedArray<Mesh> ms = sp.is_valid() ? sp->get_meshes() : TypedArray<Mesh>();
			for (int m = 0; m < ms.size() && !wanted; m++) {
				const Ref<Mesh> mesh = ms[m];
				wanted = mesh.is_valid() && mesh->has_meta(SNAME("tree_fire_years"));
			}
		}
	}
	burn_follow = wanted;
	if (!wanted || !fire || !fire->has_provider() || !r_setup.rect.has_area()) {
		return;
	}
	const Rect2 rect = r_setup.rect;
	const float cell = MAX(2.0f, MAX(rect.size.x, rect.size.y) / 511.0f);
	const int nx = CLAMP(int(Math::ceil(rect.size.x / cell)) + 1, 2, 512);
	const int ny = CLAMP(int(Math::ceil(rect.size.y / cell)) + 1, 2, 512);
	LocalVector<float> ages;
	ages.resize(nx * ny);
	bool any = false;
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const Vector2 xz = rect.position + rect.size * Vector2(float(x) / (nx - 1), float(z) / (ny - 1));
			const float a = fire->burn_age_at(Vector3(xz.x, 0.0f, xz.y));
			ages[z * nx + x] = a;
			any = any || a >= 0.0f;
		}
	}
	if (!any) {
		return;
	}
	r_setup.burn = ages;
	r_setup.burn_nx = nx;
	r_setup.burn_ny = ny;
	r_setup.burn_rect = rect;
}

// Stand age and disturbance (docs/ideas/vegetation.md, "Stand age"; WorldStand in world-contracts.md, Stand): the
// years since the last stand-replacing disturbance and its kind, on the burn grid's spacing over the map. Read when a
// species uses the stand rules or is a succession stage (TreeGenerator.make_succession).
void VegetationField3D::_read_stand(PlaceSetup &r_setup) const {
	r_setup.stand_rules.clear();
	r_setup.stand_age.clear();
	r_setup.stand_kind.clear();
	r_setup.browse_rules.clear();
	r_setup.stand_browse.clear();
	r_setup.rooting_rules.clear();
	r_setup.stand_rooting.clear();
	r_setup.stand_nx = 0;
	r_setup.stand_ny = 0;
	const WorldStand *stand = WorldContracts::stand();
	if (stand) {
		stand_seen = stand->get_stand_generation();
	}
	// The field's species, and the canopy field's trees when a species here reads the forest edge (the edge follows
	// their stand stages).
	LocalVector<Ref<Biome>> biomes;
	if (biome.is_valid()) {
		biomes.push_back(biome);
		const VegetationField3D *other = canopy_field.is_empty() ? nullptr : Object::cast_to<VegetationField3D>(get_node_or_null(canopy_field));
		if (other && other != this && other->biome.is_valid()) {
			const TypedArray<PlantSpecies> own = biome->get_species();
			for (int i = 0; i < own.size(); i++) {
				const Ref<PlantSpecies> sp = own[i];
				if (sp.is_valid() && sp->uses_forest_edge()) {
					biomes.push_back(other->biome);
					break;
				}
			}
		}
	}
	for (const Ref<Biome> &b : biomes) {
		const TypedArray<PlantSpecies> list = b->get_species();
		for (int i = 0; i < list.size(); i++) {
			const Ref<PlantSpecies> sp = list[i];
			if (sp.is_valid() && sp->uses_browse() && b == biome) {
				const Vector2 r = sp->get_rule_range(PlantSpecies::RULE_BROWSE);
				const Vector3 br(r.x, r.y, sp->get_rule_fade(PlantSpecies::RULE_BROWSE));
				if (r_setup.browse_rules.find(br) < 0) {
					r_setup.browse_rules.push_back(br);
				}
			}
			if (sp.is_valid() && sp->uses_rooting() && b == biome) {
				const Vector3 rr = sp->get_rooting_rule();
				if (r_setup.rooting_rules.find(rr) < 0) {
					r_setup.rooting_rules.push_back(rr);
				}
			}
			if (sp.is_null() || !sp->uses_stand()) {
				continue;
			}
			PlaceSetup::StandRule rule;
			sp->get_stand_rules(rule.age, rule.age_fade, rule.kind, rule.kind_fade);
			if (r_setup.stand_rules.find(rule) < 0) {
				r_setup.stand_rules.push_back(rule);
			}
		}
	}
	_read_strikes(r_setup);
	_read_browse(r_setup);
	stand_follow = !r_setup.stand_rules.is_empty() || !r_setup.browse_rules.is_empty() || !r_setup.rooting_rules.is_empty() || strike_follow || browse_follow;
	if ((r_setup.stand_rules.is_empty() && r_setup.browse_rules.is_empty() && r_setup.rooting_rules.is_empty()) || !stand || !r_setup.rect.has_area()) {
		return;
	}
	const Rect2 rect = r_setup.rect;
	const float cell = MAX(2.0f, MAX(rect.size.x, rect.size.y) / 511.0f);
	const int nx = CLAMP(int(Math::ceil(rect.size.x / cell)) + 1, 2, 512);
	const int ny = CLAMP(int(Math::ceil(rect.size.y / cell)) + 1, 2, 512);
	r_setup.stand_age.resize(nx * ny);
	r_setup.stand_kind.resize(nx * ny);
	const bool browse = !r_setup.browse_rules.is_empty();
	if (browse) {
		r_setup.stand_browse.resize(nx * ny);
	}
	const bool rooting = !r_setup.rooting_rules.is_empty();
	if (rooting) {
		r_setup.stand_rooting.resize(nx * ny);
	}
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const Vector2 xz = rect.position + rect.size * Vector2(float(x) / (nx - 1), float(z) / (ny - 1));
			const Vector3 p(xz.x, 0.0f, xz.y);
			r_setup.stand_age[z * nx + x] = stand->stand_age_at(p);
			r_setup.stand_kind[z * nx + x] = uint8_t(CLAMP(stand->disturbance_at(p), 0, 255));
			if (browse) {
				r_setup.stand_browse[z * nx + x] = stand->browse_at(p);
			}
			if (rooting) {
				r_setup.stand_rooting[z * nx + x] = stand->rooting_age_at(p);
			}
		}
	}
	r_setup.stand_nx = nx;
	r_setup.stand_ny = ny;
	r_setup.stand_rect = rect;
}

// Deferred tree variants (trees.md 5bc): the kinds the setup's area needs (any burn, strike or browse over it) are
// asked of each species' variant source; true when a species' meshes grew (its placements must be set up again).
bool VegetationField3D::_realize_variants(const PlaceSetup &p_setup, bool p_wait, LocalVector<int> *r_grown) {
	variants_waiting = false;
	if (biome.is_null()) {
		return false;
	}
	const int need = (p_setup.burn.is_empty() ? 0 : 1) | (p_setup.strikes.is_empty() ? 0 : 2) | (p_setup.browse.is_empty() ? 0 : 4);
	if (!need) {
		return false;
	}
	bool grew = false;
	const TypedArray<PlantSpecies> list = biome->get_species();
	for (int i = 0; i < list.size(); i++) {
		const Ref<PlantSpecies> sp = list[i];
		const int kinds = _deferred_kinds(sp) & need;
		if (!kinds) {
			continue;
		}
		Object *src = Object::cast_to<Object>(sp->get_meta(SNAME("_tree_variant_source"), Variant()));
		if (!src) {
			continue;
		}
		const int left = src->call(SNAME("request_variants"), sp, kinds, p_wait);
		if (left != kinds) {
			grew = true;
			if (r_grown) {
				r_grown->push_back(i);
			}
		}
		variants_waiting = variants_waiting || (left != 0 && !p_wait);
	}
	return grew;
}

// Struck trees (trees.md 5ax; WorldStand strikes in world-links.md): wanted when a species carries struck variants (mesh
// meta tree_lightning_years). The strikes over the setup's area are copied, so the placing threads read a fixed list.
void VegetationField3D::_read_strikes(PlaceSetup &r_setup) const {
	// Main thread only (setup and _stream_update): add_strike / advance_years change the list with no lock.
	r_setup.strikes.clear();
	r_setup.strike_cells.clear();
	bool wanted = false;
	if (biome.is_valid()) {
		const TypedArray<PlantSpecies> list = biome->get_species();
		for (int i = 0; i < list.size() && !wanted; i++) {
			const Ref<PlantSpecies> sp = list[i];
			wanted = (_deferred_kinds(sp) & 2) != 0;
			const TypedArray<Mesh> ms = sp.is_valid() ? sp->get_meshes() : TypedArray<Mesh>();
			for (int m = 0; m < ms.size() && !wanted; m++) {
				const Ref<Mesh> mesh = ms[m];
				wanted = mesh.is_valid() && mesh->has_meta(SNAME("tree_lightning_years"));
			}
		}
	}
	strike_follow = wanted;
	const WorldStand *stand = WorldContracts::stand();
	if (!wanted || !stand || !r_setup.rect.has_area()) {
		return;
	}
	stand->get_strikes_in(r_setup.rect, r_setup.strikes);
	const float R = WorldStand::STRIKE_RADIUS;
	for (uint32_t i = 0; i < r_setup.strikes.size(); i++) {
		const Vector3 &s = r_setup.strikes[i];
		for (int z = int(Math::floor((s.y - R) / 16.0f)); z <= int(Math::floor((s.y + R) / 16.0f)); z++) {
			for (int x = int(Math::floor((s.x - R) / 16.0f)); x <= int(Math::floor((s.x + R) / 16.0f)); x++) {
				r_setup.strike_cells[Vector2i(x, z)].push_back(i);
			}
		}
	}
}

// Years since the youngest strike whose reach holds the trunk at p_xz, -1 none (as WorldStand.strike_age_at).
float VegetationField3D::PlaceSetup::strike_at(const Vector2 &p_xz) const {
	if (strikes.is_empty()) {
		return -1.0f;
	}
	const LocalVector<uint32_t> *in = strike_cells.getptr(Vector2i(int(Math::floor(p_xz.x / 16.0f)), int(Math::floor(p_xz.y / 16.0f))));
	float r = -1.0f;
	if (in) {
		const float R = WorldStand::STRIKE_RADIUS;
		for (uint32_t i : *in) {
			const Vector3 &s = strikes[i];
			if (p_xz.distance_squared_to(Vector2(s.x, s.y)) <= R * R && (r < 0.0f || s.z < r)) {
				r = s.z;
			}
		}
	}
	return r;
}

// Browsed trees (trees.md 5az; WorldStand browse discs, world-contracts.md): wanted when a species carries browsed
// variants (mesh meta tree_browse). The pressure over the setup's area is sampled into a grid (at most 256 x 256, cells
// of 4 m or more) on the main thread, so the placing threads read a fixed copy.
void VegetationField3D::_read_browse(PlaceSetup &r_setup) const {
	r_setup.browse.clear();
	r_setup.browse_nx = 0;
	r_setup.browse_ny = 0;
	bool wanted = false;
	if (biome.is_valid()) {
		const TypedArray<PlantSpecies> list = biome->get_species();
		for (int i = 0; i < list.size() && !wanted; i++) {
			const Ref<PlantSpecies> sp = list[i];
			wanted = (_deferred_kinds(sp) & 4) != 0 || _graze_croppable(sp.ptr()); // browsed trees, or herbs the stock crop
			const TypedArray<Mesh> ms = sp.is_valid() ? sp->get_meshes() : TypedArray<Mesh>();
			for (int m = 0; m < ms.size() && !wanted; m++) {
				const Ref<Mesh> mesh = ms[m];
				wanted = mesh.is_valid() && mesh->has_meta(SNAME("tree_browse"));
			}
		}
	}
	browse_follow = wanted;
	const WorldStand *stand = WorldContracts::stand();
	if (!wanted || !stand || !r_setup.rect.has_area()) {
		return;
	}
	const Rect2 rect = r_setup.rect;
	const float cell = MAX(4.0f, MAX(rect.size.x, rect.size.y) / 255.0f);
	const int nx = CLAMP(int(Math::ceil(rect.size.x / cell)) + 1, 2, 256);
	const int ny = CLAMP(int(Math::ceil(rect.size.y / cell)) + 1, 2, 256);
	r_setup.browse.resize(nx * ny);
	bool any = false;
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const Vector2 xz = rect.position + rect.size * Vector2(float(x) / (nx - 1), float(z) / (ny - 1));
			const float b = stand->browse_at(Vector3(xz.x, 0.0f, xz.y));
			r_setup.browse[z * nx + x] = b;
			any = any || b > 0.0f;
		}
	}
	if (!any) {
		r_setup.browse.clear(); // No deer here: every tree unbrowsed, nothing to look up.
		return;
	}
	r_setup.browse_nx = nx;
	r_setup.browse_ny = ny;
	r_setup.browse_rect = rect;
}

// Browsing pressure at p_xz, bilinear over the copied grid (0 off it or where none).
float VegetationField3D::PlaceSetup::browse_at(const Vector2 &p_xz) const {
	if (browse.is_empty()) {
		return 0.0f;
	}
	const float fx = (p_xz.x - browse_rect.position.x) / browse_rect.size.x * (browse_nx - 1);
	const float fz = (p_xz.y - browse_rect.position.y) / browse_rect.size.y * (browse_ny - 1);
	if (fx < 0.0f || fz < 0.0f || fx > browse_nx - 1 || fz > browse_ny - 1) {
		return 0.0f;
	}
	const int x0 = MIN(int(fx), browse_nx - 2), z0 = MIN(int(fz), browse_ny - 2);
	const float tx = fx - x0, tz = fz - z0;
	const float *g = browse.ptr() + z0 * browse_nx + x0;
	return Math::lerp(Math::lerp(g[0], g[1], tx), Math::lerp(g[browse_nx], g[browse_nx + 1], tx), tz);
}

// The stand changed over p_area: its grid cells are read again, and the area where a species' stand weight changed is
// returned (empty when every change stayed inside every species' stage, as a year passing mostly does).
Rect2 VegetationField3D::_update_stand(PlaceSetup &r_setup, const Rect2 &p_area) const {
	const WorldStand *stand = WorldContracts::stand();
	if (!stand || r_setup.stand_age.is_empty()) {
		_read_stand(r_setup);
		if (strike_follow || browse_follow) {
			// Struck trees: the strikes added or aged there re-place it.
			return r_setup.stand_age.is_empty() ? p_area : r_setup.rect;
		}
		return r_setup.stand_age.is_empty() ? Rect2() : r_setup.rect;
	}
	if (strike_follow) {
		_read_strikes(r_setup);
	}
	if (browse_follow) {
		_read_browse(r_setup);
	}
	stand_seen = stand->get_stand_generation();
	const Rect2 &sr = r_setup.stand_rect;
	const int nx = r_setup.stand_nx, ny = r_setup.stand_ny;
	const float cx = sr.size.x / (nx - 1);
	const float cz = sr.size.y / (ny - 1);
	const int x0 = CLAMP(int(Math::floor((p_area.position.x - sr.position.x) / cx)) - 1, 0, nx - 1);
	const int x1 = CLAMP(int(Math::ceil((p_area.get_end().x - sr.position.x) / cx)) + 1, 0, nx - 1);
	const int z0 = CLAMP(int(Math::floor((p_area.position.y - sr.position.y) / cz)) - 1, 0, ny - 1);
	const int z1 = CLAMP(int(Math::ceil((p_area.get_end().y - sr.position.y) / cz)) + 1, 0, ny - 1);
	Rect2 changed;
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			const Vector2 xz = sr.position + Vector2(x * cx, z * cz);
			const Vector3 p(xz.x, 0.0f, xz.y);
			const int i = z * nx + x;
			const float age = stand->stand_age_at(p);
			const int kind = CLAMP(stand->disturbance_at(p), 0, 255);
			const float br = r_setup.stand_browse.is_empty() ? 0.0f : stand->browse_at(p);
			const float ro = r_setup.stand_rooting.is_empty() ? -1.0f : stand->rooting_age_at(p);
			if (r_setup.stand_differs(r_setup.stand_age[i], r_setup.stand_kind[i], age, kind) || (!r_setup.stand_browse.is_empty() && r_setup.browse_differs(r_setup.stand_browse[i], br)) || (!r_setup.stand_rooting.is_empty() && r_setup.rooting_differs(r_setup.stand_rooting[i], ro))) {
				const Rect2 c(xz - Vector2(cx, cz) * 0.5f, Vector2(cx, cz));
				changed = changed.has_area() ? changed.merge(c) : c;
			}
			r_setup.stand_age[i] = age;
			r_setup.stand_kind[i] = uint8_t(kind);
			if (!r_setup.stand_browse.is_empty()) {
				r_setup.stand_browse[i] = br;
			}
			if (!r_setup.stand_rooting.is_empty()) {
				r_setup.stand_rooting[i] = ro;
			}
		}
	}
	if (strike_follow || browse_follow) {
		changed = changed.has_area() ? changed.merge(p_area) : p_area;
	}
	return changed;
}

int VegetationField3D::PlaceSetup::stand_cell(const Vector2 &p_xz) const {
	if (stand_age.is_empty()) {
		return -1;
	}
	const int x = int(Math::round((p_xz.x - stand_rect.position.x) / stand_rect.size.x * (stand_nx - 1)));
	const int z = int(Math::round((p_xz.y - stand_rect.position.y) / stand_rect.size.y * (stand_ny - 1)));
	if (x < 0 || z < 0 || x >= stand_nx || z >= stand_ny) {
		return -1;
	}
	return z * stand_nx + x;
}

bool VegetationField3D::PlaceSetup::rooting_differs(float p_a0, float p_a1) const {
	if (p_a0 == p_a1) {
		return false;
	}
	for (const Vector3 &r : rooting_rules) {
		if (PlantSpecies::rooting_weight(r, p_a0) != PlantSpecies::rooting_weight(r, p_a1)) {
			return true;
		}
	}
	return false;
}

bool VegetationField3D::PlaceSetup::browse_differs(float p_b0, float p_b1) const {
	if (p_b0 == p_b1) {
		return false;
	}
	for (const Vector3 &r : browse_rules) {
		auto w = [&r](float p_v) {
			return r.z <= 0.0f ? ((p_v >= r.x && p_v <= r.y) ? 1.0f : 0.0f) : Math::smoothstep(float(r.x - r.z), float(r.x), p_v) * (1.0f - Math::smoothstep(float(r.y), float(r.y + r.z), p_v));
		};
		if (w(p_b0) != w(p_b1)) {
			return true;
		}
	}
	return false;
}

bool VegetationField3D::PlaceSetup::stand_differs(float p_age0, int p_kind0, float p_age1, int p_kind1) const {
	if (p_age0 == p_age1 && p_kind0 == p_kind1) {
		return false;
	}
	for (const StandRule &r : stand_rules) {
		if (PlantSpecies::stand_weight(r.age, r.age_fade, r.kind, r.kind_fade, p_age0, p_kind0) != PlantSpecies::stand_weight(r.age, r.age_fade, r.kind, r.kind_fade, p_age1, p_kind1)) {
			return true;
		}
	}
	return false;
}

namespace {
float cover_mask_at(const Image *p_mask, const Rect2 &p_rect, const Vector2 &p_xz, int p_channel);
float biome_share_at(const Image *p_map, const Rect2 &p_rect, const Vector2 &p_xz, int p_channel);

// Squared Euclidean distance transform of one line (Felzenszwalb and Huttenlocher 2012), in place.
void edt_1d(float *p_f, int p_n, int p_stride, LocalVector<float> &r_d, LocalVector<int> &r_v, LocalVector<float> &r_z) {
	const float inf = 1e20f;
	r_d.resize(p_n);
	r_v.resize(p_n);
	r_z.resize(p_n + 1);
	int k = 0;
	r_v[0] = 0;
	r_z[0] = -inf;
	r_z[1] = inf;
	for (int q = 1; q < p_n; q++) {
		const float fq = p_f[q * p_stride];
		float sq = 0.0f;
		while (true) {
			const int v = r_v[k];
			sq = ((fq + float(q) * q) - (p_f[v * p_stride] + float(v) * v)) / (2.0f * (q - v));
			if (sq <= r_z[k] && k > 0) {
				k--;
				continue;
			}
			break;
		}
		k++;
		r_v[k] = q;
		r_z[k] = sq;
		r_z[k + 1] = inf;
	}
	k = 0;
	for (int q = 0; q < p_n; q++) {
		while (r_z[k + 1] < q) {
			k++;
		}
		const int v = r_v[k];
		r_d[q] = float(q - v) * (q - v) + p_f[v * p_stride];
	}
	for (int q = 0; q < p_n; q++) {
		p_f[q * p_stride] = r_d[q];
	}
}

void edt_2d(LocalVector<float> &r_f, int p_nx, int p_ny) {
	LocalVector<float> d, z;
	LocalVector<int> v;
	for (int x = 0; x < p_nx; x++) {
		edt_1d(r_f.ptr() + x, p_ny, p_nx, d, v, z);
	}
	for (int y = 0; y < p_ny; y++) {
		edt_1d(r_f.ptr() + y * p_nx, p_nx, 1, d, v, z);
	}
}

struct EdgeJob {
	const void *setup = nullptr; // VegetationField3D::PlaceSetup
	LocalVector<int> canopy;
	LocalVector<const PlantSpecies *> other_canopy; // The canopy field's (kept alive by its biome).
	Rect2 rect;
	int nx = 0;
	int ny = 0;
	uint8_t *in = nullptr;
};
} // namespace

void VegetationField3D::_edge_row(void *p_job, uint32_t p_row) {
	EdgeJob &job = *static_cast<EdgeJob *>(p_job);
	const PlaceSetup &su = *static_cast<const PlaceSetup *>(job.setup);
	const Image *mask = su.mask_img.ptr();
	for (int x = 0; x < job.nx; x++) {
		const Vector2 xz = job.rect.position + job.rect.size * Vector2(float(x) / (job.nx - 1), float(p_row) / (job.ny - 1));
		const Vector3 p(xz.x, 0.0f, xz.y);
		float sum = 0.0f;
		for (int s : job.canopy) {
			const PlantSpecies *sp = su.species[s].sp.ptr();
			float suit = sp->get_suitability(su.map, p);
			if (suit > 0.0f && sp->get_mask_channel() >= 0) {
				const float m = CLAMP(cover_mask_at(mask, su.mask_rect, xz, sp->get_mask_channel()), 0.0f, 1.0f);
				suit *= sp->is_mask_invert() ? 1.0f - m : m;
			}
			if (suit > 0.0f && !su.exclusions.is_empty()) {
				suit *= 1.0f - su.exclusions.keep_out(xz);
			}
			if (suit > 0.0f && su.biome_channel >= 0) {
				suit *= biome_share_at(su.biome_img.ptr(), su.biome_rect, xz, su.biome_channel);
			}
			if (suit > 0.0f && !su.stand_rules.is_empty() && sp->uses_stand()) {
				Vector2 a, k;
				float af, kf;
				sp->get_stand_rules(a, af, k, kf);
				const int sc = su.stand_cell(xz);
				suit *= PlantSpecies::stand_weight(a, af, k, kf, sc < 0 ? -1.0f : su.stand_age[sc], sc < 0 ? 0 : int(su.stand_kind[sc]));
			}
			sum += suit * sp->get_density();
			if (sum >= EDGE_CLOSED) {
				break;
			}
		}
		for (uint32_t i = 0; i < job.other_canopy.size() && sum < EDGE_CLOSED; i++) {
			const PlantSpecies *sp = job.other_canopy[i];
			float suit = sp->get_suitability(su.map, p);
			if (suit > 0.0f && !su.stand_rules.is_empty() && sp->uses_stand()) {
				Vector2 a, k;
				float af, kf;
				sp->get_stand_rules(a, af, k, kf);
				const int sc = su.stand_cell(xz);
				suit *= PlantSpecies::stand_weight(a, af, k, kf, sc < 0 ? -1.0f : su.stand_age[sc], sc < 0 ? 0 : int(su.stand_kind[sc]));
			}
			sum += suit * sp->get_density();
		}
		job.in[p_row * job.nx + x] = sum >= EDGE_CLOSED ? 1 : 0;
	}
}

// Forest edges (docs/ideas/vegetation.md, "Forest edges"): where the field's canopy species would close the canopy,
// from their rules, patches, masks, stand stages and density (not from the placed crowns, which stream round the
// camera: every tile must see the same edge), then the signed distance to that forest's edge by an exact Euclidean
// distance transform both ways (Felzenszwalb and Huttenlocher 2012). Edge species, understory trees (a shade rule)
// and the field's own forest-edge users are not counted as canopy.
void VegetationField3D::_read_forest_edge(PlaceSetup &r_setup) const {
	r_setup.edge.clear();
	r_setup.edge_nx = 0;
	r_setup.edge_ny = 0;
	EdgeJob job;
	bool wanted = false;
	for (uint32_t s = 0; s < r_setup.species.size(); s++) {
		const Ref<PlantSpecies> &sp = r_setup.species[s].sp;
		if (sp.is_null()) {
			continue;
		}
		if (sp->uses_forest_edge()) {
			wanted = true;
		} else if (sp->get_canopy_radius() > 0.0f && !sp->uses_shade() && sp->get_density() > 0.0f) {
			job.canopy.push_back(int(s));
		}
	}
	// A floor under another field's forest (canopy_field): its canopy species count too (without their masks).
	if (wanted && r_setup.other && r_setup.other->biome.is_valid()) {
		const TypedArray<PlantSpecies> list = r_setup.other->biome->get_species();
		for (int i = 0; i < list.size(); i++) {
			const Ref<PlantSpecies> sp = list[i];
			if (sp.is_valid() && !sp->uses_forest_edge() && sp->get_canopy_radius() > 0.0f && !sp->uses_shade() && sp->get_density() > 0.0f) {
				job.other_canopy.push_back(sp.ptr());
			}
		}
	}
	if (!wanted || (job.canopy.is_empty() && job.other_canopy.is_empty()) || !r_setup.map || !r_setup.rect.has_area()) {
		return;
	}
	const Rect2 rect = r_setup.rect;
	const float cell = MAX(2.0f, MAX(rect.size.x, rect.size.y) / 511.0f);
	const int nx = CLAMP(int(Math::ceil(rect.size.x / cell)) + 1, 2, 512);
	const int ny = CLAMP(int(Math::ceil(rect.size.y / cell)) + 1, 2, 512);
	LocalVector<uint8_t> in;
	in.resize(nx * ny);
	job.setup = &r_setup;
	job.rect = rect;
	job.nx = nx;
	job.ny = ny;
	job.in = in.ptr();
	WorkerThreadPool *wtp = WorkerThreadPool::get_singleton();
	wtp->wait_for_group_task_completion(wtp->add_native_group_task(&VegetationField3D::_edge_row, &job, ny, -1, true, "VegetationField3D forest edge"));
	bool any_in = false;
	bool any_out = false;
	for (uint8_t v : in) {
		any_in = any_in || v;
		any_out = any_out || !v;
	}
	if (!any_in) {
		return;
	}
	const float inf = 1e20f;
	LocalVector<float> to_out, to_in;
	to_out.resize(nx * ny);
	to_in.resize(nx * ny);
	for (int i = 0; i < nx * ny; i++) {
		to_out[i] = in[i] ? inf : 0.0f;
		to_in[i] = in[i] ? 0.0f : inf;
	}
	if (any_out) {
		edt_2d(to_out, nx, ny);
	}
	edt_2d(to_in, nx, ny);
	const float cx = rect.size.x / (nx - 1);
	r_setup.edge.resize(nx * ny);
	for (int i = 0; i < nx * ny; i++) {
		// The edge lies half a cell past the last forest node.
		r_setup.edge[i] = in[i] ? (any_out ? MIN((Math::sqrt(to_out[i]) - 0.5f) * cx, 1000.0f) : 1000.0f) : -MIN((Math::sqrt(to_in[i]) - 0.5f) * cx, 1000.0f);
	}
	r_setup.edge_nx = nx;
	r_setup.edge_ny = ny;
	r_setup.edge_rect = rect;
}

float VegetationField3D::PlaceSetup::edge_at(const Vector2 &p_xz) const {
	if (edge.is_empty()) {
		return -1000.0f;
	}
	const float gx = CLAMP((p_xz.x - edge_rect.position.x) / edge_rect.size.x * (edge_nx - 1), 0.0f, float(edge_nx - 1));
	const float gz = CLAMP((p_xz.y - edge_rect.position.y) / edge_rect.size.y * (edge_ny - 1), 0.0f, float(edge_ny - 1));
	const int ix = MIN(int(gx), edge_nx - 2), iz = MIN(int(gz), edge_ny - 2);
	const float fx = gx - ix, fz = gz - iz;
	const float *r0 = &edge[iz * edge_nx + ix];
	const float *r1 = r0 + edge_nx;
	return Math::lerp(Math::lerp(r0[0], r0[1], fx), Math::lerp(r1[0], r1[1], fx), fz);
}

Vector2 VegetationField3D::PlaceSetup::edge_open(const Vector2 &p_xz) const {
	if (edge.is_empty()) {
		return Vector2();
	}
	const float h = edge_rect.size.x / (edge_nx - 1);
	const Vector2 g(edge_at(p_xz + Vector2(h, 0.0f)) - edge_at(p_xz - Vector2(h, 0.0f)), edge_at(p_xz + Vector2(0.0f, h)) - edge_at(p_xz - Vector2(0.0f, h)));
	return g.length_squared() > 1e-8f ? -g.normalized() : Vector2();
}

// A species that grows only in a passing context (burns, a stand stage after a disturbance, forest edges): the maps
// made from rules alone (far shell, cover map, sward shade) leave it out, as they would spread it over all its ground.
bool VegetationField3D::_context_only(const PlantSpecies *p_sp) {
	if (p_sp->uses_burn_age()) {
		return true;
	}
	if (p_sp->uses_stand()) {
		Vector2 a, k;
		float af, kf;
		p_sp->get_stand_rules(a, af, k, kf);
		if (PlantSpecies::stand_weight(a, af, k, kf, -1.0f, 0) <= 0.0f) {
			return true;
		}
	}
	if (p_sp->uses_forest_edge()) {
		Vector2 r;
		float f;
		p_sp->get_forest_edge_rule(r, f);
		if (r.y < 10000.0f) {
			return true;
		}
	}
	if (p_sp->uses_browse() && p_sp->rule_weight(PlantSpecies::RULE_BROWSE, 0.0f) <= 0.0f) {
		return true; // Only where deer browse.
	}
	if (p_sp->uses_rooting() && PlantSpecies::rooting_weight(p_sp->get_rooting_rule(), -1.0f) <= 0.0f) {
		return true; // Only where boar rooted.
	}
	return false;
}

template <typename T>
static void _copy_vector(LocalVector<T> &r_to, const LocalVector<T> &p_from) {
	r_to.resize(p_from.size());
	for (uint32_t i = 0; i < p_from.size(); i++) {
		r_to[i] = p_from[i];
	}
}

void VegetationField3D::_copy_context(const PlaceSetup &p_setup) {
	RWLockWrite guard(context_lock);
	_copy_vector(context.burn, p_setup.burn);
	context.burn_nx = p_setup.burn_nx;
	context.burn_ny = p_setup.burn_ny;
	context.burn_rect = p_setup.burn_rect;
	_copy_vector(context.stand_rules, p_setup.stand_rules);
	_copy_vector(context.stand_age, p_setup.stand_age);
	_copy_vector(context.stand_kind, p_setup.stand_kind);
	_copy_vector(context.browse_rules, p_setup.browse_rules);
	_copy_vector(context.stand_browse, p_setup.stand_browse);
	_copy_vector(context.rooting_rules, p_setup.rooting_rules);
	_copy_vector(context.stand_rooting, p_setup.stand_rooting);
	context.stand_nx = p_setup.stand_nx;
	context.stand_ny = p_setup.stand_ny;
	context.stand_rect = p_setup.stand_rect;
	_copy_vector(context.edge, p_setup.edge);
	context.edge_nx = p_setup.edge_nx;
	context.edge_ny = p_setup.edge_ny;
	context.edge_rect = p_setup.edge_rect;
	_copy_vector(context.sand, p_setup.sand);
	context.sand_nx = p_setup.sand_nx;
	context.sand_ny = p_setup.sand_ny;
	context.sand_rect = p_setup.sand_rect;
	context_valid = true;
}

// How much a context-only species (_context_only) grows at a point by the last setup's grids, as placement weighs it:
// burn age, stand age and kind, forest edge. 0 without a setup.
float VegetationField3D::_context_weight(const PlantSpecies *p_sp, const Vector2 &p_xz) const {
	if (!context_valid) {
		return 0.0f;
	}
	float w = 1.0f;
	if (p_sp->uses_burn_age()) {
		w *= p_sp->rule_weight(PlantSpecies::RULE_BURN_AGE, context.burn_at(p_xz));
	}
	if (w > 0.0f && p_sp->uses_stand()) {
		Vector2 a, k;
		float af, kf;
		p_sp->get_stand_rules(a, af, k, kf);
		const int sc = context.stand_cell(p_xz);
		w *= PlantSpecies::stand_weight(a, af, k, kf, sc < 0 ? -1.0f : context.stand_age[sc], sc < 0 ? 0 : int(context.stand_kind[sc]));
	}
	if (w > 0.0f && p_sp->uses_browse()) {
		w *= p_sp->rule_weight(PlantSpecies::RULE_BROWSE, context.browse_cell(context.stand_cell(p_xz)));
	}
	if (w > 0.0f && p_sp->uses_rooting()) {
		w *= PlantSpecies::rooting_weight(p_sp->get_rooting_rule(), context.rooting_cell(context.stand_cell(p_xz)));
	}
	if (w > 0.0f && p_sp->uses_forest_edge()) {
		Vector2 r;
		float f;
		p_sp->get_forest_edge_rule(r, f);
		const float e = context.edge.is_empty() && r.y >= 10000.0f ? r.y : context.edge_at(p_xz);
		w *= f <= 0.0f ? ((e >= r.x && e <= r.y) ? 1.0f : 0.0f) : Math::smoothstep(float(r.x) - f, float(r.x), e) * (1.0f - Math::smoothstep(float(r.y), float(r.y) + f, e));
	}
	return w;
}

// Flowing water (PlantSpecies.RULE_WATER_FLOW, docs/ideas/vegetation.md): rooted water plants thin as the current
// rises and are rare above 1 m/s (Chambers et al. 1991), so a river's reeds keep to its slow margins. The current is
// WorldWater.flow_at, read here on the main thread (a river's live flow belongs to the physics thread): first once per
// map cell that holds water or borders it, then on FLOW_CELL cells only round the map cells where the water moves, so
// still lakes and ponds cost one read a map cell. Elsewhere it reads 0.
void VegetationField3D::_read_water_flow(PlaceSetup &r_setup) const {
	r_setup.flow.clear();
	bool wanted = false;
	if (biome.is_valid()) {
		const TypedArray<PlantSpecies> list = biome->get_species();
		for (int i = 0; i < list.size() && !wanted; i++) {
			const Ref<PlantSpecies> sp = list[i];
			wanted = sp.is_valid() && sp->uses_water_flow();
		}
	}
	const WorldWater *water = WorldContracts::water();
	const TerrainDataMap3D *map = r_setup.map;
	if (!wanted || !water || !water->has_provider() || !map || !r_setup.rect.has_area()) {
		return;
	}
	const Rect2 mr = map->get_map_rect();
	const int res = MAX(map->get_resolution(), 2);
	const float texel = MAX(mr.size.x / res, FLOW_CELL);
	const Rect2 area = mr.intersection(r_setup.rect);
	const int nx = MAX(int(Math::ceil(area.size.x / texel)), 1);
	const int nz = MAX(int(Math::ceil(area.size.y / texel)), 1);
	auto speed_at = [&](const Vector2 &p_xz) {
		const Vector3 ground(p_xz.x, map->get_height_at(Vector3(p_xz.x, 0.0f, p_xz.y)), p_xz.y);
		const Vector3 v = water->flow_at(ground);
		return Vector2(v.x, v.z).length();
	};
	// Coarse: the current at each wet or shore map cell's centre (-1 dry).
	LocalVector<float> coarse;
	coarse.resize(nx * nz);
	bool any = false;
	for (int z = 0; z < nz; z++) {
		for (int x = 0; x < nx; x++) {
			const Vector2 c = area.position + Vector2((x + 0.5f) * texel, (z + 0.5f) * texel);
			const Vector3 c3(c.x, 0.0f, c.y);
			const bool wet = map->get_water_depth_at(c3) > 0.0f || map->get_water_distance_at(c3) < texel * 1.5f;
			const float sp = wet ? speed_at(c) : -1.0f;
			coarse[z * nx + x] = sp;
			any = any || sp > 0.0f;
		}
	}
	if (!any) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_msec();
	// Fine: FLOW_CELL cells over every map cell next to moving water (its margins and banks included).
	const int sub = MAX(int(Math::ceil(texel / FLOW_CELL)), 1);
	for (int z = 0; z < nz; z++) {
		for (int x = 0; x < nx; x++) {
			if (coarse[z * nx + x] < 0.0f) {
				continue;
			}
			float near = 0.0f;
			for (int dz = -1; dz <= 1; dz++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int xx = x + dx, zz = z + dz;
					if (xx >= 0 && zz >= 0 && xx < nx && zz < nz) {
						near = MAX(near, coarse[zz * nx + xx]);
					}
				}
			}
			if (near <= 0.0f) {
				continue;
			}
			const Vector2 o = area.position + Vector2(x, z) * texel;
			for (int j = 0; j < sub; j++) {
				for (int i = 0; i < sub; i++) {
					const Vector2 q = o + Vector2((i + 0.5f) * texel / sub, (j + 0.5f) * texel / sub);
					const Vector2i key(int(Math::floor(q.x / FLOW_CELL)), int(Math::floor(q.y / FLOW_CELL)));
					if (r_setup.flow.has(key)) {
						continue;
					}
					const float sp = speed_at(Vector2((key.x + 0.5f) * FLOW_CELL, (key.y + 0.5f) * FLOW_CELL));
					if (sp > 0.0f) {
						r_setup.flow.insert(key, sp);
					}
				}
			}
		}
	}
	print_verbose(vformat("VegetationField3D %s: the current on %d cells of %.0f m, read in %d ms.", get_name(), r_setup.flow.size(), FLOW_CELL, OS::get_singleton()->get_ticks_msec() - t0));
}

float VegetationField3D::PlaceSetup::flow_at(const Vector2 &p_xz) const {
	if (flow.is_empty()) {
		return 0.0f;
	}
	// Bilinear between the cell centres; a cell with no current (dry, still) reads 0.
	const Vector2 g = p_xz / FLOW_CELL - Vector2(0.5f, 0.5f);
	const Vector2i c(int(Math::floor(g.x)), int(Math::floor(g.y)));
	const Vector2 f = g - Vector2(c);
	auto at = [&](int p_dx, int p_dz) {
		const float *v = flow.getptr(Vector2i(c.x + p_dx, c.y + p_dz));
		return v ? *v : 0.0f;
	};
	return Math::lerp(Math::lerp(at(0, 0), at(1, 0), float(f.x)), Math::lerp(at(0, 1), at(1, 1), float(f.x)), float(f.y));
}

float VegetationField3D::PlaceSetup::burn_at(const Vector2 &p_xz) const {
	if (burn.is_empty()) {
		return -1.0f;
	}
	const int x = int(Math::round((p_xz.x - burn_rect.position.x) / burn_rect.size.x * (burn_nx - 1)));
	const int z = int(Math::round((p_xz.y - burn_rect.position.y) / burn_rect.size.y * (burn_ny - 1)));
	if (x < 0 || z < 0 || x >= burn_nx || z >= burn_ny) {
		return -1.0f;
	}
	return burn[z * burn_nx + x];
}

float VegetationField3D::PlaceSetup::mobility_at(const Vector2 &p_xz) const {
	if (mobility.is_empty()) {
		return -1.0f;
	}
	const float gx = (p_xz.x - mobility_rect.position.x) / mobility_rect.size.x * (mobility_nx - 1);
	const float gz = (p_xz.y - mobility_rect.position.y) / mobility_rect.size.y * (mobility_ny - 1);
	if (gx < 0.0f || gz < 0.0f || gx > mobility_nx - 1 || gz > mobility_ny - 1) {
		return -1.0f;
	}
	const int ix = MIN(int(gx), mobility_nx - 2), iz = MIN(int(gz), mobility_ny - 2);
	const float fx = gx - ix, fz = gz - iz;
	const float *r0 = &mobility[iz * mobility_nx + ix];
	const float *r1 = r0 + mobility_nx;
	// The edge of the sand: nearest, so -1 does not blend into the sand's values.
	if (MIN(MIN(r0[0], r0[1]), MIN(r1[0], r1[1])) < 0.0f) {
		return (fx < 0.5f ? (fz < 0.5f ? r0[0] : r1[0]) : (fz < 0.5f ? r0[1] : r1[1]));
	}
	return Math::lerp(Math::lerp(r0[0], r0[1], fx), Math::lerp(r1[0], r1[1], fx), fz);
}

float VegetationField3D::PlaceSetup::sand_at(const Vector2 &p_xz) const {
	if (sand.is_empty() || !sand_rect.has_area()) {
		return 0.0f;
	}
	const float gx = (p_xz.x - sand_rect.position.x) / sand_rect.size.x * (sand_nx - 1);
	const float gz = (p_xz.y - sand_rect.position.y) / sand_rect.size.y * (sand_ny - 1);
	if (gx < 0.0f || gz < 0.0f || gx > sand_nx - 1 || gz > sand_ny - 1) {
		return 0.0f;
	}
	const int ix = MIN(int(gx), sand_nx - 2), iz = MIN(int(gz), sand_ny - 2);
	const float fx = gx - ix, fz = gz - iz;
	const float *r0 = &sand[iz * sand_nx + ix];
	const float *r1 = r0 + sand_nx;
	return Math::lerp(Math::lerp(r0[0], r0[1], fx), Math::lerp(r1[0], r1[1], fx), fz);
}

// Small items as real geometry out to where they are still detail_pixels tall (vegetation_detail.h, the rule the
// rock field's ground detail uses), so a fallen leaf or a twig is drawn as far as it can be seen, and no further.
float VegetationField3D::_species_range(const Ref<PlantSpecies> &p_species, real_t p_pixel_angle) const {
	if (p_species.is_null()) {
		return 0.0f;
	}
	const float hand = p_species->get_visibility_range();
	if (!detail_reach || hand <= 0.0f || p_species->get_detail_size() <= 0.0f) {
		return hand;
	}
	const float reach = float(VegetationDetail::reach(p_species->get_detail_size(), detail_pixels, p_pixel_angle));
	return MAX(hand, MIN(reach, detail_max_range));
}

float VegetationField3D::get_species_range(int p_species) const {
	if (biome.is_null() || p_species < 0 || p_species >= biome->get_species().size()) {
		return 0.0f;
	}
	return _species_range(biome->get_species()[p_species], VegetationDetail::pixel_angle(this, detail_reference_height));
}

// One species' placement setup (part of _make_setup; also run again for a species whose meshes grew, trees.md 5bc).
void VegetationField3D::_setup_species(PlaceSetup &r_setup, int s, const Ref<PlantSpecies> &p_sp, real_t pixel) {
	PlaceSpecies &ps = r_setup.species[s];
	ps.sp = p_sp;
	if (ps.sp.is_null()) {
		return;
	}
	{
		// Flower drifts (flower_drifts): a showy meadow flower with no drift of its own takes its preset's; the species
		// remembers it was given one (meta drift_auto), so switching flower_drifts off takes it back.
		PlantSpecies *sp = const_cast<PlantSpecies *>(ps.sp.ptr());
		const bool autod = sp->has_meta(SNAME("drift_auto"));
		if (flower_drifts && sp->get_drift_scale() <= 0.0f && sp->get_coupe_rotation() <= 0 && sp->get_patch_ring() <= 0.0f && !sp->is_patch_invert()) {
			int preset = int(sp->get_meta(SNAME("plant_preset"), -1));
			const TypedArray<Mesh> pm = sp->get_meshes();
			if (preset < 0 && !pm.is_empty()) {
				const Ref<Mesh> m0 = pm[0];
				preset = m0.is_valid() ? int(m0->get_meta(SNAME("preset"), -1)) : -1;
			}
			const float d = preset >= 0 ? PlantGenerator::get_flower_drift(preset) : 0.0f;
			if (d > 0.0f) {
				sp->set_drift_scale(d);
				sp->set_meta(SNAME("drift_auto"), true);
			}
		} else if (!flower_drifts && autod) {
			sp->set_drift_scale(0.0f);
			sp->remove_meta(SNAME("drift_auto"));
		}
	}
	ps.range = _species_range(ps.sp, pixel);
	if (streaming && far_shell && !ps.sp->get_meshes().is_empty()) {
		ps.far_albedo = _mesh_albedo(ps.sp->get_meshes()[0]);
	}
	// The far tail streams only (each tile's cells hold the ranks its distance keeps); small items keep their
	// pixel reach.
	ps.reach = streaming && far_reach > 1.0f && ps.range > 0.0f && ps.sp->get_detail_size() <= 0.0f ? ps.range * far_reach : ps.range;
	const TypedArray<Mesh> meshes = ps.sp->get_meshes();
	for (int i = 0; i < meshes.size(); i++) {
		ps.meshes.push_back(meshes[i]);
	}
	const TypedArray<Mesh> near = ps.sp->get_near_meshes();
	for (int i = 0; i < near.size(); i++) {
		ps.near_meshes.push_back(near[i]);
	}
	ps.pattern = _get_pattern(ps.sp->get_spacing() / Math::sqrt(ps.sp->get_drift_gain()), s); // A copy: the cache may grow. Drifts: closer, where they grow.
	ps.footprint = ps.sp->get_footprint();
	r_setup.max_footprint = MAX(r_setup.max_footprint, ps.footprint);
	const float canopy_r = ps.sp->get_canopy_radius();
	if (canopy_r <= 0.0f) {
		for (const Ref<Mesh> &m : ps.meshes) {
			if (m.is_valid()) {
				const AABB bb = _rest_aabb(m);
				ps.spread = MAX(ps.spread, MAX(MAX(Math::abs(bb.position.x), Math::abs(bb.get_end().x)), MAX(Math::abs(bb.position.z), Math::abs(bb.get_end().z))));
			}
		}
	}
	if (canopy_r > 0.0f && ps.meshes.size() > 0 && ps.meshes[0].is_valid()) {
		ps.canopy_top = _rest_aabb(ps.meshes[0]).get_end().y;
		ps.stem_foot = _foot_radius(ps.meshes[0], ps.footprint > 0.0f ? ps.footprint : 1.0f);
		ps.canopy_base = _crown_base(ps.meshes[0]);
	}
	ps.crown_max = canopy_r * MAX(ps.sp->get_scale_range().x, ps.sp->get_scale_range().y);
	r_setup.crown_max = MAX(r_setup.crown_max, ps.crown_max);
	// Trees shaped by the place (the trees module): flagged by the wind, and bank forms whose
	// ground falls towards mesh +Z.
	ps.wind_flag = bool(ps.sp->get_meta(SNAME("wind_flag"), false));
	{
		const Vector2 fd = ps.sp->get_meta(SNAME("fall_dir"), Vector2());
		ps.fall_dir = fd.length_squared() > 1e-8f ? fd.normalized() : Vector2();
		ps.fall_downhill = bool(ps.sp->get_meta(SNAME("fall_downhill"), false));
		ps.fall_scatter = float(ps.sp->get_meta(SNAME("fall_scatter"), 0.0f));
		ps.fall_water = float(ps.sp->get_meta(SNAME("fall_to_water"), 0.0f));
	}
	// Forest edge trees (trees' make_edge): low branches on one side, turned to face the open.
	ps.open_side = Vector2();
	for (const Ref<Mesh> &m : ps.meshes) {
		if (m.is_valid() && m->has_meta(SNAME("tree_open_side"))) {
			const Vector3 o = m->get_meta(SNAME("tree_open_side"));
			const Vector2 o2(o.x, o.z);
			ps.open_side = o2.length_squared() > 1e-8f ? o2.normalized() : Vector2();
			break;
		}
	}
	ps.far_widen = bool(ps.sp->get_meta(SNAME("far_widen"), false));
	ps.far_hull_range = float(ps.sp->get_meta(SNAME("far_hull_range"), 0.0f));
	ps.clone_scale = float(ps.sp->get_meta(SNAME("clone_scale"), 0.0f));
	if (ps.far_widen && bool(ps.sp->get_meta(SNAME("far_skyline"), true)) && !ps.meshes.is_empty() && ps.meshes[0].is_valid()) {
		// Meta far_skyline = false: thinned on the skyline too.
		ps.far_top = _rest_aabb(ps.meshes[0]).get_end().y;
	}
	{
		bool any_bank = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_bank = any_bank || (m.is_valid() && m->has_meta(SNAME("tree_ground_slope")));
		}
		if (any_bank) {
			for (const Ref<Mesh> &m : ps.meshes) {
				const Vector2 gs = m.is_valid() ? Vector2(m->get_meta(SNAME("tree_ground_slope"), Vector2())) : Vector2();
				ps.bank_slopes.push_back(gs.x);
			}
		}
	}
	{
		// Cut when a hay meadow is mown: the plant generator's herbs that stand over the stubble (by preset, or by the
		// plant shader on a hand-made species' meshes; not trees or shrubs with a canopy, mounds, dung, wrack or bank sod).
		float top = 0.0f;
		for (const Ref<Mesh> &m : ps.meshes) {
			if (m.is_valid()) {
				top = MAX(top, _rest_aabb(m).get_end().y);
			}
		}
		const int preset = int(p_sp->get_meta(SNAME("plant_preset"), -1));
		const bool herb = preset >= 0 ? !PlantGenerator::is_ground_feature(preset) : (!ps.meshes.is_empty() && PlantGenerator::is_plant_mesh(ps.meshes[0]));
		bool mound = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			mound = mound || (m.is_valid() && m->has_meta(SNAME("sward_mound")));
		}
		ps.hay_cut = herb && !mound && p_sp->get_canopy_radius() <= 0.0f && !p_sp->uses_bank_edge() && top > 0.12f;
		// Bare-ground species (crusts, desert annuals, those tagged bare_ground) live between the clumps; the rest are
		// the clumps.
		ps.bare_cover = herb && !mound && p_sp->get_canopy_radius() <= 0.0f && preset != PlantGenerator::PRESET_SOIL_CRUST && preset != PlantGenerator::PRESET_DESERT_ANNUALS && !bool(p_sp->get_meta(SNAME("bare_ground"), false));
		ps.graze_crop = ps.hay_cut && _graze_croppable(p_sp.ptr());
		ps.base_variants = int(ps.meshes.size());
		if (ps.hay_cut) {
			// Always, so a meadow mown later needs no new setup. The same plants cut at the stubble (7.5 to 10 cm; GrassField3D.hay_meadows): their stalks stand in the
			// mown meadow until they grow back.
			for (int i = 0; i < ps.base_variants; i++) {
				Ref<ArrayMesh> cut = _cut_mesh(ps.meshes[i], 0.085f);
				cut->set_meta(SNAME("hay_cut_of"), ps.meshes[i]);
				ps.meshes.push_back(cut);
			}
		}
	}
	{
		// Bank roots (PlantGenerator.make_bank_roots): per variant, the face angle it was grown on.
		bool any_face = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_face = any_face || (m.is_valid() && m->has_meta(SNAME("bank_face_slope")));
		}
		if (any_face) {
			for (const Ref<Mesh> &m : ps.meshes) {
				ps.face_slopes.push_back(m.is_valid() ? float(m->get_meta(SNAME("bank_face_slope"), 0.0f)) : 0.0f);
			}
		}
	}
	{
		// Stilt-rooted trees (trees' wet forests): the mesh origin is the stem's foot on its tussock, the ground at
		// the root tips lies tree_base_lift below it.
		bool any_lift = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_lift = any_lift || (m.is_valid() && m->has_meta(SNAME("tree_base_lift")));
		}
		if (any_lift) {
			for (const Ref<Mesh> &m : ps.meshes) {
				ps.base_lifts.push_back(m.is_valid() ? float(m->get_meta(SNAME("tree_base_lift"), 0.0f)) : 0.0f);
			}
		}
	}
	{
		bool any_fire = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_fire = any_fire || (m.is_valid() && m->has_meta(SNAME("tree_fire_years")));
		}
		if (any_fire) {
			bool any_band = false;
			for (const Ref<Mesh> &m : ps.meshes) {
				const float fy = (m.is_valid() && m->has_meta(SNAME("tree_fire_years"))) ? float(m->get_meta(SNAME("tree_fire_years"))) : -1.0f;
				ps.fire_years.push_back(fy);
				ps.fire_years_max = MAX(ps.fire_years_max, fy);
				any_band = any_band || (m.is_valid() && m->has_meta(SNAME("tree_fire_band")));
			}
			if (any_band) {
				for (const Ref<Mesh> &m : ps.meshes) {
					ps.fire_bands.push_back((m.is_valid() && m->has_meta(SNAME("tree_fire_band"))) ? Vector2(m->get_meta(SNAME("tree_fire_band"))) : Vector2(-1.0f, -1.0f));
				}
			}
		}
	}
	{
		// Struck variants (trees.md 5ax): their years since the strike, -1 for the others.
		bool any_strike = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_strike = any_strike || (m.is_valid() && m->has_meta(SNAME("tree_lightning_years")));
		}
		ps.strike_years.clear();
		ps.strike_years_max = 0.0f;
		if (any_strike) {
			for (const Ref<Mesh> &m : ps.meshes) {
				const float sy = (m.is_valid() && m->has_meta(SNAME("tree_lightning_years"))) ? float(m->get_meta(SNAME("tree_lightning_years"))) : -1.0f;
				ps.strike_years.push_back(sy);
				ps.strike_years_max = MAX(ps.strike_years_max, sy);
			}
		}
		// Flood-marked variants (trees.md 5av): their silt line's height and age, unflooded ones (0, -1).
		ps.flood_marks.clear();
		bool any_flood = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_flood = any_flood || (m.is_valid() && m->has_meta(SNAME("tree_flood")));
		}
		if (any_flood) {
			for (const Ref<Mesh> &m : ps.meshes) {
				ps.flood_marks.push_back((m.is_valid() && m->has_meta(SNAME("tree_flood"))) ? Vector2(m->get_meta(SNAME("tree_flood"))) : Vector2(0.0f, -1.0f));
			}
		}
		// Browsed variants (trees.md 5az): marked by mesh meta tree_browse.
		ps.browsed.clear();
		bool any_browse = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			any_browse = any_browse || (m.is_valid() && m->has_meta(SNAME("tree_browse")));
		}
		if (any_browse) {
			for (const Ref<Mesh> &m : ps.meshes) {
				ps.browsed.push_back((m.is_valid() && m->has_meta(SNAME("tree_browse"))) ? 1 : 0);
			}
		}
	}
	ps.frontal = ps.sp->get_wind_frontal_area();
	if (ps.frontal < 0.0f) {
		ps.frontal = 0.0f;
		if (ps.meshes.size() > 0 && ps.meshes[0].is_valid()) {
			// A tuft's leaves hide about 0.4 of its outline (optical porosity 0.6, grasses).
			const AABB bb = _rest_aabb(ps.meshes[0]);
			ps.frontal = 0.4f * MAX(bb.get_end().y, 0.0f) * 0.5f * (bb.size.x + bb.size.z);
		}
	}
	const Color far_srgb = ps.sp->get_far_color();
	ps.far_color = Color(far_srgb.r, far_srgb.g, far_srgb.b).srgb_to_linear() * Color(1, 1, 1, 0) + Color(0, 0, 0, far_srgb.a);
	// Fallen wood from the trees module: each mesh's axis (docs/ideas/forest-floor.md, 6.6).
	if (bool(ps.sp->get_meta(SNAME("deadwood"), false))) {
		const float smax = MAX(ps.sp->get_scale_range().x, ps.sp->get_scale_range().y);
		for (const Ref<Mesh> &m : ps.meshes) {
			PackedFloat32Array axis;
			if (m.is_valid() && m->has_meta(SNAME("tree_deadwood_axis"))) {
				axis = m->get_meta(SNAME("tree_deadwood_axis"));
			}
			if (axis.size() < 7) {
				axis.clear();
			} else {
				const float reach = MAX(Vector3(axis[0], axis[1], axis[2]).length(), Vector3(axis[3], axis[4], axis[5]).length()) + axis[6];
				ps.deadwood_reach = MAX(ps.deadwood_reach, reach * smax);
			}
			ps.deadwood_axes.push_back(axis);
			ps.deadwood_features.push_back(m.is_valid() && m->has_meta(SNAME("tree_deadwood_features")) ? PackedFloat32Array(m->get_meta(SNAME("tree_deadwood_features"))) : PackedFloat32Array());
			ps.deadwood_pits.push_back(m.is_valid() && m->has_meta(SNAME("tree_root_pit")) ? PackedFloat32Array(m->get_meta(SNAME("tree_root_pit"))) : PackedFloat32Array());
		}
	}
	// The quality levels thin ground plants; trees, and wood that other plants grow on, stay whole unless they opt in.
	const PlantSpecies::DensityScaling scaling = ps.sp->get_density_scaling();
	ps.density_scaled = scaling == PlantSpecies::DENSITY_SCALING_ON || (scaling == PlantSpecies::DENSITY_SCALING_AUTO && ps.sp->get_canopy_radius() <= 0.0f && ps.deadwood_reach <= 0.0f);
	// A stone under the roots (trees.md 5q): the floor keeps clear of it as of a root pit. The
	// bank shear only lifts the mesh, so its footprint across the ground holds.
	{
		const float smax = MAX(ps.sp->get_scale_range().x, ps.sp->get_scale_range().y);
		bool any_stone = false;
		for (const Ref<Mesh> &m : ps.meshes) {
			PackedFloat32Array st;
			if (m.is_valid() && m->has_meta(SNAME("tree_root_stone"))) {
				st = m->get_meta(SNAME("tree_root_stone"));
			}
			if (st.size() >= 6) {
				any_stone = true;
				ps.stone_reach = MAX(ps.stone_reach, (Vector2(st[0], st[2]).length() + MAX(st[3], st[5]) + ROOT_STONE_MARGIN) * smax);
			} else {
				st.clear();
			}
			ps.root_stones.push_back(st);
		}
		if (!any_stone) {
			ps.root_stones.clear();
		}
	}
	if (ps.sp->get_deadwood_rule() == PlantSpecies::DEADWOOD_BESIDE) {
		r_setup.deadwood_reach = MAX(r_setup.deadwood_reach, ps.sp->get_deadwood_band());
	}
}

bool VegetationField3D::_make_setup(PlaceSetup &r_setup) {
	hay_seen = GrassField3D::get_hay_generation(); // Placed with the meadows as they are now.
	_update_bark_detail(); // The species are final by now.
	r_setup = PlaceSetup();
	ERR_FAIL_COND_V_MSG(biome.is_null(), false, "VegetationField3D: no biome.");
	TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	ERR_FAIL_COND_V_MSG(!map || !map->is_baked(), false, "VegetationField3D: data_map must point to a baked TerrainDataMap3D.");
	r_setup.map = map;
	r_setup.rect = map->get_map_rect();
	r_setup.to_local = get_global_transform().affine_inverse();
	r_setup.global_xf = get_global_transform();
	r_setup.tile_size = tile_size;
	r_setup.seed = seed;
	// The density mask, read once on the CPU (bilinear, clamped to its rect; outside it a species
	// with a channel grows as if the mask were 1).
	if (density_mask.is_valid() && density_mask_rect.has_area()) {
		r_setup.mask_img = density_mask->get_image();
		if (r_setup.mask_img.is_valid() && r_setup.mask_img->is_compressed()) {
			r_setup.mask_img = r_setup.mask_img->duplicate();
			r_setup.mask_img->decompress();
		}
		r_setup.mask_rect = density_mask_rect;
	}
	r_setup.exclusions.read(WorldExclusion3D::KIND_PLANTS, get_instance_id());
	_read_biome(r_setup);
	r_setup.obstacles = obstacle_grid;
	r_setup.obstacles.rocks.unref(); // Workers read it: a job takes its own stones (_rocks_for).
	r_setup.rocks_any = !obstacle_grid.is_empty() || _get_rock_field() != nullptr;
	r_setup.paths = path_grid;
	r_setup.crop_fields = GrassField3D::get_crop_field_mask();
	_follow_holes(map);
	r_setup.holes.read(VegetationHoles::source_of(map));
	r_setup.removals = plant_removals;
	{
		const TerrainGenerator3D *gen = VegetationHoles::source_of(map);
		r_setup.dunes = gen && gen->get_dune_rect().has_area() ? gen : nullptr;
		r_setup.coast = gen && gen->has_sea_result() ? gen : nullptr;
		r_setup.sea_y = gen ? float(gen->get_sea_level() + gen->get_height_offset()) : 0.0f;
		_read_sand(gen, r_setup);
		// Every field on a sand sea reads it: sand plants by their mobility rule, and the rest to keep off the sand.
		_read_sand_mobility(gen, r_setup);
		// Oases at desert springs, for the species that use them.
		bool spring_rule = false;
		const TypedArray<PlantSpecies> sl = biome->get_species();
		for (int i = 0; i < sl.size() && !spring_rule; i++) {
			const Ref<PlantSpecies> sp = sl[i];
			spring_rule = sp.is_valid() && sp->uses_spring();
		}
		if (spring_rule) {
			r_setup.springs.build(gen);
		}
		springs_seen = r_setup.springs;
		// Nebkhas: the sand mounds desert shrubs build (terrain-gen; docs/ideas/vegetation.md, "Nebkhas").
		if (gen && gen->get_nebkha_density() > 0.0f) {
			r_setup.nebkhas = gen->get_nebkhas(r_setup.rect);
			for (int i = 0; i < r_setup.nebkhas.size(); i++) {
				const Vector4 n = r_setup.nebkhas[i];
				r_setup.nebkha_grid[Vector2i(int(Math::floor(n.x / NEBKHA_CELL)), int(Math::floor(n.z / NEBKHA_CELL)))].push_back(i);
			}
		}
	}
	// Oasis spring pools (OasisSprings3D, the water thread's): their shores, for the species that grow round them.
	r_setup.pools.clear();
	r_setup.pool_bounds.clear();
	if (!spring_pools.is_empty() && is_inside_tree()) {
		Node *op = get_node_or_null(spring_pools);
		if (op && op->has_method("get_pool_count") && op->has_method("get_outline")) {
			const int count = op->call("get_pool_count");
			for (int i = 0; i < count; i++) {
				const PackedVector2Array outline = op->call("get_outline", i);
				if (outline.size() < 3) {
					continue;
				}
				Rect2 b(outline[0], Vector2());
				for (const Vector2 &q : outline) {
					b.expand_to(q);
				}
				r_setup.pools.push_back(outline);
				r_setup.pool_bounds.push_back(b);
			}
		}
	}
	_read_burn_age(r_setup);
	_read_water_flow(r_setup);
	_read_stand(r_setup);
	_realize_variants(r_setup, true);
	r_setup.stone_tops = stone_top_grid;
	r_setup.stone_top_normals = stone_top_grid_normals;
	// Another field's crowns (canopy_field): a camera-local herb layer under a world forest.
	r_setup.other = canopy_field.is_empty() ? nullptr : Object::cast_to<VegetationField3D>(get_node_or_null(canopy_field));
	if (r_setup.other == this) {
		r_setup.other = nullptr;
	}
	// Leaf drift downwind: litter_wind, or else the weather's wind (autumn gales carry leaves
	// furthest; 10 m/s leans the drift by half).
	Vector2 skew = litter_wind;
	if (skew == Vector2() && !weather_map.is_empty()) {
		const WeatherMap3D *wm = Object::cast_to<WeatherMap3D>(get_node_or_null(weather_map));
		if (wm && wm->get_wind_direction() != Vector2()) {
			skew = wm->get_wind_direction().normalized() * (0.05f * wm->get_wind_speed());
		}
	}
	r_setup.litter_skew = skew.limit_length(0.8f);
	r_setup.wind_dir = skew.length_squared() > 1e-8f ? skew.normalized() : Vector2();
	r_setup.litter_reach = 3.0f * LITTER_SPREAD * (1.0f + r_setup.litter_skew.length());
	litter_skew = r_setup.litter_skew;
	const TypedArray<PlantSpecies> species_list = biome->get_species();
	const int count = species_list.size();
	r_setup.species.resize(count);
	const real_t pixel = VegetationDetail::pixel_angle(this, detail_reference_height);
	for (int s = 0; s < count; s++) {
		_setup_species(r_setup, s, species_list[s], pixel);
	}
	// Halo: how far around a tile each species must be placed for the tile to come out exactly
	// as in one placement of the whole map. Only earlier species act on later ones (footprints
	// keep later plants out, crowns shade them), so walking back from the last species each
	// one's halo is the furthest any later species, itself placed over its own halo, reaches it.
	for (int s = count - 1; s >= 0; s--) {
		PlaceSpecies &ps = r_setup.species[s];
		if (ps.sp.is_null()) {
			continue;
		}
		float halo = 0.0f;
		for (int s2 = s + 1; s2 < count; s2++) {
			const PlaceSpecies &later = r_setup.species[s2];
			if (later.sp.is_null()) {
				continue;
			}
			if (ps.footprint + later.footprint > 0.0f) {
				halo = MAX(halo, later.halo + ps.footprint + later.footprint);
			}
			if (ps.crown_max > 0.0f && (later.sp->uses_shade() || later.sp->uses_conifer())) {
				halo = MAX(halo, later.halo + ps.crown_max * 1.4f);
			}
			if (ps.crown_max > 0.0f && later.sp->uses_litter()) {
				halo = MAX(halo, later.halo + ps.crown_max + r_setup.litter_reach);
			}
			if (ps.stone_reach > 0.0f) {
				halo = MAX(halo, later.halo + ps.stone_reach);
			}
			if (ps.deadwood_reach > 0.0f && later.sp->get_deadwood_rule() != PlantSpecies::DEADWOOD_IGNORE) {
				halo = MAX(halo, later.halo + ps.deadwood_reach + later.sp->get_deadwood_band());
			}
		}
		ps.halo = halo;
	}
	bool canopy_after = false;
	for (int s = count - 1; s >= 0; s--) {
		PlaceSpecies &ps = r_setup.species[s];
		ps.canopy_after = canopy_after;
		canopy_after = canopy_after || ps.crown_max > 0.0f || ps.deadwood_reach > 0.0f || ps.stone_reach > 0.0f;
	}
	r_setup.grid_cell = MAX(1.0f, r_setup.max_footprint * 2.0f);
	r_setup.sun_mean = VegetationLight::sun_mean(map);
	// Nebkha shrubs: each mound is crowned by one of them, picked by the mound's hash.
	for (int s = 0; s < count; s++) {
		PlaceSpecies &ps = r_setup.species[s];
		ps.colonnade = ps.sp.is_valid() ? Vector2(ps.sp->get_meta("colonnade", Vector2())) : Vector2();
		if (ps.colonnade.x <= 0.0f || ps.colonnade.y <= 0.0f) {
			ps.colonnade = Vector2();
		}
		if (ps.sp.is_valid() && bool(ps.sp->get_meta("nebkha", false))) {
			ps.nebkha_slot = r_setup.nebkha_count++;
		} else if (ps.sp.is_valid() && bool(ps.sp->get_meta("desert", false)) && bool(ps.sp->get_meta("woody_shrub", false)) && !bool(ps.sp->get_meta("oasis", false))) {
			ps.desert_shrub = true;
		}
	}
	// How far past a tile's edge its placements read the rocks: the halo they are placed in, and the widest rock query
	// of _place() (a rock foot's shelter, the gap between stones, a stem or log's clearance, a ground plant's leaves,
	// the leaf drift at a drift cell's centre).
	float nebkha_h = 0.0f;
	for (int i = 0; i < r_setup.nebkhas.size(); i++) {
		nebkha_h = MAX(nebkha_h, float(r_setup.nebkhas[i].w));
	}
	for (const PlaceSpecies &ps : r_setup.species) {
		if (ps.sp.is_null()) {
			continue;
		}
		const float smax = MAX(ps.sp->get_scale_range().x, ps.sp->get_scale_range().y);
		float q = MAX(4.0f * PlantSpecies::ROCK_FOOT_REACH, 6.0f * PlantSpecies::STONE_GAP_REACH);
		q = MAX(q, DRIFT_CELL * float(Math::SQRT2) + 1.6f);
		q = MAX(q, ps.deadwood_reach + OBSTACLE_MARGIN);
		q = MAX(q, ps.stem_foot * smax + OBSTACLE_MARGIN);
		q = MAX(q, ps.spread * smax);
		if (ps.nebkha_slot >= 0) {
			q = MAX(q, NEBKHA_CROWN * NEBKHA_RADIUS * nebkha_h * 1.1f); // A mound's shrub, scaled to its crown.
		}
		r_setup.rock_reach = MAX(r_setup.rock_reach, ps.halo + q);
	}
	r_setup.rock_reach += 1.0f;
	_read_forest_edge(r_setup);
	_read_plant_survey(r_setup);
	return true;
}

// Known plants (docs/ideas/survey-terrain.md, item 2). Each record's variant: of its species' living, unmarked variants
// (no fire, strike or browse form: a survey says none), the one whose unit-scale height needs the least scaling to the
// record's (log ratio) and, with a crown radius, whose crown-to-height ratio is nearest the record's (log ratio added).
// Scaled uniformly to the height, so a tree keeps its own proportions. Unit-scale height and crown: the rest AABB's top
// over the origin (the mesh's foot) and its half-width.
void VegetationField3D::_read_plant_survey(PlaceSetup &r_setup) const {
	r_setup.known.clear();
	r_setup.known_tiles.clear();
	r_setup.known_complete = false;
	const Ref<PlantSurvey> survey = plant_survey;
	if (survey.is_null() || survey->get_count() == 0) {
		return;
	}
	const int count = r_setup.species.size();
	LocalVector<LocalVector<Vector2>> forms; // per species, per variant: unit height, unit crown radius (0: not to be used)
	forms.resize(count);
	for (int s = 0; s < count; s++) {
		const PlaceSpecies &ps = r_setup.species[s];
		if (ps.sp.is_null() || ps.nebkha_slot >= 0 || ps.colonnade.x > 0.0f || ps.deadwood_reach > 0.0f) {
			continue; // mounds, colonnades and logs are placed by their own sources
		}
		const int nv = MAX(1, ps.base_variants > 0 ? ps.base_variants : int(ps.meshes.size()));
		forms[s].resize(nv);
		for (int v = 0; v < nv; v++) {
			forms[s][v] = Vector2();
			if (v >= int(ps.meshes.size()) || ps.meshes[v].is_null()) {
				continue;
			}
			const bool special = (v < int(ps.fire_years.size()) && ps.fire_years[v] >= 0.0f) || (v < int(ps.strike_years.size()) && ps.strike_years[v] >= 0.0f) || (v < int(ps.browsed.size()) && ps.browsed[v]) || (v < int(ps.flood_marks.size()) && ps.flood_marks[v].x > 0.0f);
			if (special) {
				continue;
			}
			const AABB ab = _rest_aabb(ps.meshes[v]);
			const float top = float(ab.get_end().y);
			if (top > 1e-3f) {
				forms[s][v] = Vector2(top, 0.5f * float(MAX(ab.size.x, ab.size.z)));
			}
		}
	}
	const float ts = r_setup.tile_size;
	int unmatched = 0;
	for (int i = 0; i < survey->get_count(); i++) {
		const int s = survey->get_species_of(i);
		if (s < 0 || s >= count || forms[s].is_empty()) {
			unmatched++;
			continue;
		}
		const Vector3 pos = survey->get_position(i);
		const float h = survey->get_height(i);
		if (h < survey->get_min_height()) {
			continue; // under the survey's own detection floor (lidR lmf hmin, 2 m): not a record to place
		}
		const float c = survey->get_crown_radius(i);
		int best = -1;
		float best_d = 1e30f;
		for (int v = 0; v < int(forms[s].size()); v++) {
			const Vector2 f = forms[s][v];
			if (f.x <= 0.0f) {
				continue;
			}
			const float dh = Math::log(h / f.x);
			float d = dh * dh;
			if (c > 0.0f && f.y > 0.0f) {
				const float df = Math::log((c / h) / (f.y / f.x));
				d += df * df;
			}
			if (d < best_d) {
				best_d = d;
				best = v;
			}
		}
		if (best < 0) {
			unmatched++;
			continue;
		}
		PlaceSetup::Known k;
		k.xz = Vector2(pos.x, pos.z);
		k.scale = h / forms[s][best].x;
		k.crown = c;
		k.height = h;
		k.species = s;
		k.variant = best;
		r_setup.known.push_back(k);
		r_setup.known_tiles[Vector2i(int(Math::floor(k.xz.x / ts)), int(Math::floor(k.xz.y / ts)))].push_back(r_setup.known.size() - 1);
	}
	if (unmatched > 0) {
		WARN_PRINT(vformat("VegetationField3D: %d of %d known plants have no species of this field to place them as (PlantSurvey.kind_species).", unmatched, survey->get_count()));
	}
	r_setup.known_complete = survey->is_complete();
	r_setup.known_area = survey->get_complete_area();
}

void VegetationField3D::set_plant_survey(const Ref<Resource> &p_survey) {
	ERR_FAIL_COND_MSG(p_survey.is_valid() && !Object::cast_to<PlantSurvey>(p_survey.ptr()), "plant_survey takes a PlantSurvey.");
	plant_survey = p_survey;
}

bool VegetationField3D::PlaceSetup::near_nebkha(const Vector2 &p_xz) const {
	if (nebkhas.is_empty()) {
		return false;
	}
	const int cx = int(Math::floor(p_xz.x / NEBKHA_CELL)), cz = int(Math::floor(p_xz.y / NEBKHA_CELL));
	for (int dz = -1; dz <= 1; dz++) {
		for (int dx = -1; dx <= 1; dx++) {
			const LocalVector<int> *cell = nebkha_grid.getptr(Vector2i(cx + dx, cz + dz));
			if (!cell) {
				continue;
			}
			for (int i : *cell) {
				const Vector4 n = nebkhas[i];
				const float reach = NEBKHA_RADIUS * n.w + NEBKHA_CLEAR;
				if (Vector2(n.x - p_xz.x, n.z - p_xz.y).length_squared() < reach * reach) {
					return true;
				}
			}
		}
	}
	return false;
}

namespace {

// Shade from a list of crowns in a hash grid (see VegetationField3D::_shade_at()).
template <typename Grid, typename Crowns>
float crown_shade(const Grid &p_grid, const Crowns &p_crowns, float p_reach, float p_cell, const Vector2 &p_xz, float *r_conifer) {
	if (r_conifer) {
		*r_conifer = 0.0f;
	}
	if (p_crowns.is_empty()) {
		return 0.0f;
	}
	const int r = int(Math::ceil(p_reach / p_cell));
	const Vector2i gc(int(Math::floor(p_xz.x / p_cell)), int(Math::floor(p_xz.y / p_cell)));
	float transmit = 1.0f;
	float needles = 0.0f;
	float weight = 0.0f;
	for (int dz = -r; dz <= r; dz++) {
		for (int dx = -r; dx <= r; dx++) {
			const LocalVector<int> *bucket = p_grid.getptr(gc + Vector2i(dx, dz));
			if (!bucket) {
				continue;
			}
			for (int idx : *bucket) {
				const auto &c = p_crowns[idx];
				const float d = c.xz.distance_to(p_xz) / c.radius;
				if (d >= 1.4f) {
					continue;
				}
				const float block = c.opacity * (1.0f - Math::smoothstep(0.6f, 1.4f, d));
				transmit *= 1.0f - block;
				// The stand type: each crown's share of the cover overhead.
				needles += block * c.conifer;
				weight += block;
			}
		}
	}
	if (r_conifer && weight > 0.0f) {
		*r_conifer = needles / weight;
	}
	return 1.0f - transmit;
}

// Whether a point lies within a stem's foot (Crown::stem, plus a margin), from crowns in a hash
// grid of CROWN_CELL cells; feet are under 2 m across, so the 3 x 3 cells round the point hold them.
template <typename Grid, typename Crowns>
bool stem_in(const Grid &p_grid, const Crowns &p_crowns, const Vector2 &p_xz, float p_margin, float p_cell) {
	if (p_crowns.is_empty()) {
		return false;
	}
	const Vector2i gc(int(Math::floor(p_xz.x / p_cell)), int(Math::floor(p_xz.y / p_cell)));
	for (int dz = -1; dz <= 1; dz++) {
		for (int dx = -1; dx <= 1; dx++) {
			const LocalVector<int> *bucket = p_grid.getptr(gc + Vector2i(dx, dz));
			if (!bucket) {
				continue;
			}
			for (int idx : *bucket) {
				const auto &c = p_crowns[idx];
				const float r = c.stem + p_margin;
				if (c.stem > 0.0f && c.xz.distance_squared_to(p_xz) < r * r) {
					return true;
				}
			}
		}
	}
	return false;
}

// Plants that are not salt or sand plants (no coast, dune, slack or sand sea rule) keep off the sea and its shore: the
// sea floor (the data map's water depth lets bank plants stand in up to 0.5 to 0.7 m of fresh water, as alder carr does,
// but sea water kills them) and the beach face the swash and spring tides wet. Faded over the first metre above the
// generator's sea level and over its beach mask's 0.3 to 0.7 (both widths drawn, for a coast whose tidal range the
// generator does not model).
static float _salt_keep(const TerrainGenerator3D *p_coast, float p_sea_y, const Vector2 &p_xz) {
	const Vector3 cp(p_xz.x, 0.0f, p_xz.y);
	const float above = float(p_coast->get_height(cp)) - p_sea_y;
	if (above <= 0.0f) {
		return 0.0f;
	}
	return Math::smoothstep(0.0f, 1.0f, above) * (1.0f - Math::smoothstep(0.3f, 0.7f, float(p_coast->get_beach_at(cp))));
}

// The summer water table's depth under a dune slack (TerrainGenerator3D.get_water_table_depth_at), m down from the
// ground, - for standing water; 1000 off the dune belt (NaN there) or without a dune generator.
static float _water_table_at(const TerrainGenerator3D *p_dunes, const Vector2 &p_xz) {
	if (!p_dunes) {
		return 1000.0f;
	}
	const float d = float(p_dunes->get_water_table_depth_at(Vector3(p_xz.x, 0.0f, p_xz.y)));
	return Math::is_nan(d) ? 1000.0f : d;
}

// Leaf fall from the crowns (docs/ideas/forest-floor.md, step 6, "Where it lands"): every crown
// drops its leaves under itself and, with an exponential tail (Ferrari and Sugita 1996), past its
// edge over LITTER_SPREAD metres, so edges and clearings get a drift that thins outwards. Summed
// as a deposit and turned into cover: about 1 under closed crowns.
// p_skew leans the tail downwind (its direction, the way the wind blows toward; its length k makes
// the drift reach 1 + k times as far downwind and 1 - k times as far upwind).
template <typename Grid, typename Crowns>
float crown_litter(const Grid &p_grid, const Crowns &p_crowns, float p_reach, float p_cell, const Vector2 &p_xz, const Vector2 &p_skew) {
	if (p_crowns.is_empty()) {
		return 0.0f;
	}
	const int r = int(Math::ceil(p_reach / p_cell));
	const Vector2i gc(int(Math::floor(p_xz.x / p_cell)), int(Math::floor(p_xz.y / p_cell)));
	float deposit = 0.0f;
	for (int dz = -r; dz <= r; dz++) {
		for (int dx = -r; dx <= r; dx++) {
			const LocalVector<int> *bucket = p_grid.getptr(gc + Vector2i(dx, dz));
			if (!bucket) {
				continue;
			}
			for (int idx : *bucket) {
				const auto &c = p_crowns[idx];
				const Vector2 to = p_xz - c.xz;
				const float dist = to.length();
				const float beyond = dist - c.radius;
				if (beyond <= 0.0f) {
					deposit += c.opacity * (1.0f - c.conifer);
					continue;
				}
				const float spread = VegetationField3D::LITTER_SPREAD * (1.0f + to.dot(p_skew) / dist);
				if (beyond > 3.0f * spread) {
					continue;
				}
				deposit += c.opacity * (1.0f - c.conifer) * Math::exp(-beyond / spread);
			}
		}
	}
	return 1.0f - Math::exp(-3.0f * deposit);
}

} // namespace

// Places the species over the tiles of p_tiles (tile coordinates), in priority order. With
// p_halo each species is also placed around them as far as later species need it (its halo),
// so the tiles come out as they would in one placement of the whole map; plants outside
// p_tiles are not returned. Reads only p_setup and the data map: safe on a worker thread.
namespace {

// Logs in a hash grid of DEADWOOD_CELL cells: each in every cell its footprint overlaps.
template <typename Grid, typename Log>
void deadwood_insert(Grid &r_grid, const Log &p_log, int p_index, float p_cell) {
	const float x0 = MIN(p_log.a.x, p_log.b.x) - p_log.radius, x1 = MAX(p_log.a.x, p_log.b.x) + p_log.radius;
	const float z0 = MIN(p_log.a.z, p_log.b.z) - p_log.radius, z1 = MAX(p_log.a.z, p_log.b.z) + p_log.radius;
	for (int cz = int(Math::floor(z0 / p_cell)); cz <= int(Math::floor(z1 / p_cell)); cz++) {
		for (int cx = int(Math::floor(x0 / p_cell)); cx <= int(Math::floor(x1 / p_cell)); cx++) {
			r_grid[Vector2i(cx, cz)].push_back(p_index);
		}
	}
}

// The log whose side is nearest the point (within p_reach), seen from above: a log is a cylinder
// round its axis, so over its footprint the upper surface stands sqrt(r^2 - d^2) over the axis.
template <typename Grid, typename Logs, typename Hit>
// p_min_radius: only wood at least that thick (a plant beside logs, not the sticks round them).
bool deadwood_nearest(const Grid &p_grid, const Logs &p_logs, const Vector2 &p_xz, float p_reach, float p_cell, Hit &r_hit, float p_min_radius = 0.0f) {
	if (p_logs.is_empty()) {
		return false;
	}
	bool found = false;
	const int cx0 = int(Math::floor((p_xz.x - p_reach) / p_cell)), cx1 = int(Math::floor((p_xz.x + p_reach) / p_cell));
	const int cz0 = int(Math::floor((p_xz.y - p_reach) / p_cell)), cz1 = int(Math::floor((p_xz.y + p_reach) / p_cell));
	for (int cz = cz0; cz <= cz1; cz++) {
		for (int cx = cx0; cx <= cx1; cx++) {
			const auto *bucket = p_grid.getptr(Vector2i(cx, cz));
			if (!bucket) {
				continue;
			}
			for (int idx : *bucket) {
				const auto &d = p_logs[idx];
				if (d.pit || d.feature >= 0 || d.radius < p_min_radius) {
					continue;
				}
				const Vector2 a(d.a.x, d.a.z), ab = Vector2(d.b.x, d.b.z) - a;
				const float len2 = ab.length_squared();
				const float t = len2 > 1e-8f ? CLAMP((p_xz - a).dot(ab) / len2, 0.0f, 1.0f) : 0.0f;
				const Vector2 off = p_xz - (a + ab * t);
				const float dist = off.length();
				const float side = dist - d.radius;
				if (side > p_reach || side >= r_hit.side) {
					continue;
				}
				found = true;
				r_hit.side = side;
				r_hit.radius = d.radius;
				r_hit.across = dist > 1e-5f ? off / dist : Vector2();
				const Vector3 c = d.a.lerp(d.b, t);
				r_hit.axis_y = c.y;
				const float h = d.radius * d.radius - dist * dist;
				if (h > 0.0f) {
					const float up = Math::sqrt(h);
					r_hit.top = c.y + up;
					r_hit.normal = Vector3(off.x, up, off.y) / MAX(d.radius, 1e-4f);
				} else {
					r_hit.top = c.y;
					r_hit.normal = Vector3(0, 1, 0);
				}
			}
		}
	}
	return found;
}

// The nearest feature (Deadwood.feature: a crack or bark edge on a log's surface) to a point, across
// the ground within p_reach, at p_low to p_high over p_ground and facing out sideways (not the top);
// r_any: whether there are features in reach at all.
template <typename Grid, typename Logs>
bool deadwood_feature_nearest(const Grid &p_grid, const Logs &p_logs, const Vector3 &p_pos, float p_reach, float p_low, float p_high, float p_ground, float p_cell, Vector3 &r_point, Vector3 &r_normal, bool &r_any, float &r_best) {
	bool found = false;
	const int cx0 = int(Math::floor((p_pos.x - p_reach) / p_cell)), cx1 = int(Math::floor((p_pos.x + p_reach) / p_cell));
	const int cz0 = int(Math::floor((p_pos.z - p_reach) / p_cell)), cz1 = int(Math::floor((p_pos.z + p_reach) / p_cell));
	for (int cz = cz0; cz <= cz1; cz++) {
		for (int cx = cx0; cx <= cx1; cx++) {
			const auto *bucket = p_grid.getptr(Vector2i(cx, cz));
			if (!bucket) {
				continue;
			}
			for (int idx : *bucket) {
				const auto &d = p_logs[idx];
				if (d.feature < 0) {
					continue;
				}
				const float dist = Vector2(d.a.x - p_pos.x, d.a.z - p_pos.z).length();
				if (dist > p_reach) {
					continue;
				}
				r_any = true;
				const Vector3 n = (d.b - d.a).normalized();
				const float over = d.a.y - p_ground;
				if (over < p_low || over > p_high || n.y > 0.75f || Vector2(n.x, n.z).length_squared() < 0.04f) {
					continue;
				}
				// Nearest, and a check a little before a peel edge (a crack splits the wood open).
				const float score = dist + (d.feature == 1 ? 0.0f : 0.05f);
				if (score < r_best) {
					r_best = score;
					r_point = d.a;
					r_normal = n;
					found = true;
				}
			}
		}
	}
	return found;
}

// Whether the point lies in a root pit (Deadwood.pit) of the list.
template <typename Grid, typename Logs>
bool deadwood_pit(const Grid &p_grid, const Logs &p_logs, const Vector2 &p_xz, float p_cell) {
	const auto *bucket = p_grid.getptr(Vector2i(int(Math::floor(p_xz.x / p_cell)), int(Math::floor(p_xz.y / p_cell))));
	if (!bucket) {
		return false;
	}
	for (int idx : *bucket) {
		const auto &d = p_logs[idx];
		if (d.pit && Vector2(p_xz.x - d.a.x, p_xz.y - d.a.z).length_squared() < d.radius * d.radius) {
			return true;
		}
	}
	return false;
}

} // namespace

bool VegetationField3D::_pit_at(const Vector2 &p_xz) const {
	RWLockRead guard(crown_lock);
	return deadwood_pit(deadwood_grid, deadwood, p_xz, DEADWOOD_CELL);
}

int VegetationField3D::get_deadwood_count() const {
	RWLockRead guard(crown_lock);
	int n = 0;
	for (const Deadwood &d : deadwood) {
		n += d.feature < 0 && !d.stone ? 1 : 0; // Logs and pits, not the places on them nor root stones.
	}
	return n;
}

// The placed log whose side is nearest the point, within reach: side (m from its side across the
// ground, negative under it), radius, top (height of its upper surface there) and normal; empty
// when there is none.
Dictionary VegetationField3D::get_deadwood_at(const Vector3 &p_global_position, float p_reach, float p_min_radius) const {
	DeadwoodHit hit;
	Dictionary d;
	if (_deadwood_at(Vector2(p_global_position.x, p_global_position.z), MAX(p_reach, 0.0f), hit, MAX(p_min_radius, 0.0f))) {
		d["side"] = hit.side;
		d["radius"] = hit.radius;
		d["top"] = hit.top;
		d["normal"] = hit.normal;
		d["across"] = Vector3(hit.across.x, 0.0f, hit.across.y);
	}
	return d;
}

bool VegetationField3D::_deadwood_at(const Vector2 &p_xz, float p_reach, DeadwoodHit &r_hit, float p_min_radius) const {
	RWLockRead guard(crown_lock);
	return deadwood_nearest(deadwood_grid, deadwood, p_xz, p_reach, DEADWOOD_CELL, r_hit, p_min_radius);
}

bool VegetationField3D::_deadwood_feature_at(const Vector3 &p_pos, float p_reach, float p_low, float p_high, float p_ground, Vector3 &r_point, Vector3 &r_normal, bool &r_any) const {
	RWLockRead guard(crown_lock);
	float best = 1e9f;
	return deadwood_feature_nearest(deadwood_grid, deadwood, p_pos, p_reach, p_low, p_high, p_ground, DEADWOOD_CELL, r_point, r_normal, r_any, best);
}

// The placed logs, for other fields' plants (canopy_field) and get_deadwood_at().
void VegetationField3D::_publish_deadwood(const LocalVector<const LocalVector<Deadwood> *> &p_lists) {
	RWLockWrite guard(crown_lock);
	deadwood.clear();
	deadwood_grid.clear();
	deadwood_max_radius = 0.0f;
	for (const LocalVector<Deadwood> *list : p_lists) {
		for (const Deadwood &d : *list) {
			deadwood.push_back(d);
			deadwood_insert(deadwood_grid, d, deadwood.size() - 1, DEADWOOD_CELL);
			deadwood_max_radius = MAX(deadwood_max_radius, d.radius);
		}
	}
}

VegetationField3D::StreamGround::StreamGround(uint32_t p_species) {
	species.resize(p_species);
	for (Species *&sp : species) {
		sp = memnew(Species);
	}
}

VegetationField3D::StreamGround::~StreamGround() {
	for (Species *sp : species) {
		for (const KeyValue<Vector2i, GroundTile *> &kv : sp->tiles) {
			if (kv.value && kv.value != &bare) {
				memdelete(kv.value);
			}
		}
		memdelete(sp);
	}
}

// For a tile a job places anyway: whether its plants are the ones all others take.
bool VegetationField3D::StreamGround::claim(int p_species, const Vector2i &p_tile) {
	Species &sp = *species[p_species];
	MutexLock lock(sp.mutex);
	if (sp.tiles.has(p_tile)) {
		return false;
	}
	sp.tiles.insert(p_tile, nullptr);
	return true;
}

void VegetationField3D::StreamGround::erase(Species &r_species, const Vector2i &p_tile) {
	GroundTile *t = r_species.tiles[p_tile];
	if (t != &bare) {
		memdelete(t);
	}
	r_species.tiles.erase(p_tile);
}

void VegetationField3D::PlaceRun::free_own_tiles() {
	for (GroundTile *t : own_tiles) {
		memdelete(t);
	}
	own_tiles.clear();
	halo_tiles.clear();
}

// Whether a species' plants on a tile are the same whichever tiles are placed with it: not where it reads what its own
// earlier plants left (a tree's shade, litter or root pits, which come in the order of the tiles), nor where its leaf
// drifts are read before the last of what they gather against.
bool VegetationField3D::_ground_shared(const PlaceSetup &p_setup, int p_species) const {
	const PlaceSpecies &ps = p_setup.species[p_species];
	const PlantSpecies *sp = ps.sp.ptr();
	const bool drifts = sp->uses_litter() || sp->uses_litter_drift();
	if (drifts && (ps.canopy_after || ps.deadwood_reach > 0.0f)) {
		return false;
	}
	const bool shaded = drifts || sp->uses_shade() || sp->uses_conifer() || (sp->is_stone_top() && sp->get_stone_top_damp() != 0.0f);
	return !(sp->get_canopy_radius() > 0.0f && shaded) && !(ps.stone_reach > 0.0f && ps.deadwood_reach <= 0.0f);
}

int VegetationField3D::_ground_next(PlaceRun &r_run, int p_species, const Rect2i &p_halo_tiles, const Rect2i &p_core, const Rect2 &p_reach, float p_tile_size, bool &r_claimed) {
	StreamGround::Species &gs = *r_run.ground->species[p_species];
	MutexLock lock(gs.mutex);
	while (true) {
		bool waiting = false;
		for (int k = 0; k < int(r_run.halo_tiles.size()); k++) {
			if (r_run.halo_tiles[k]) {
				continue;
			}
			const Vector2i tile = p_halo_tiles.position + Vector2i(k % p_halo_tiles.size.x, k / p_halo_tiles.size.x);
			if (p_core.has_point(tile)) {
				continue; // Its plants are drawn, so it is placed here whoever else has it, once the rest is in.
			}
			GroundTile *const *known = gs.tiles.getptr(tile);
			if (known) {
				if (*known) {
					r_run.halo_tiles[k] = *known;
					r_run.ground->shared_count.increment();
				} else {
					waiting = true;
				}
				continue;
			} else {
				// Past this run's reach the earlier species are not all placed: such a tile is its own, for the points within it.
				r_claimed = p_reach.encloses(Rect2(Vector2(tile) * p_tile_size, Vector2(p_tile_size, p_tile_size)));
			}
			if (r_claimed) {
				gs.tiles.insert(tile, nullptr);
			}
			return k;
		}
		if (!waiting) {
			return -1;
		}
		gs.placed.wait(lock); // One tile of one species: claimed only while a worker is at it.
	}
}

void VegetationField3D::_ground_store(PlaceRun &r_run, int p_species, const Vector2i &p_tile, int p_index, bool p_claimed, GroundTile *p_ground) {
	StreamGround &ground = *r_run.ground;
	if (p_ground->is_empty()) {
		memdelete(p_ground);
		p_ground = &ground.bare;
	}
	if (p_index >= 0) {
		r_run.halo_tiles[p_index] = p_ground;
	}
	if (p_claimed) {
		StreamGround::Species &gs = *ground.species[p_species];
		MutexLock lock(gs.mutex);
		gs.tiles[p_tile] = p_ground;
		gs.placed.notify_all();
		ground.placed_count.increment();
	} else {
		if (p_ground != &ground.bare) {
			r_run.own_tiles.push_back(p_ground);
		}
		ground.alone_count.increment();
	}
}

VegetationField3D::BankEdge VegetationField3D::_ground_bank(StreamGround *p_ground, int p_species, const TerrainDataMap3D *p_map, const Vector2 &p_xz, bool p_face) {
	if (p_ground) {
		StreamGround::Species &gs = *p_ground->species[p_species];
		MutexLock lock(gs.mutex);
		if (const BankEdge *known = gs.banks.getptr(p_xz)) {
			return *known;
		}
	}
	BankEdge e;
	e.drop = _bank_edge(p_map, p_xz, e.dir, e.ahead, p_face ? &e.face : nullptr);
	if (p_ground) {
		StreamGround::Species &gs = *p_ground->species[p_species];
		MutexLock lock(gs.mutex);
		gs.banks.insert(p_xz, e);
	}
	return e;
}

void VegetationField3D::_place(const PlaceSetup &p_setup, const Rect2i &p_tiles, bool p_halo, LocalVector<TileOut> &r_tiles, const VegetationObstacles *p_rocks) const {
	PlaceRun run;
	_place_run(p_setup, p_tiles, p_halo, r_tiles, p_rocks, run, 0);
}

// _place() in slices: species after species, halo tile after halo tile, until p_deadline_usec (0: none) has passed,
// then false with where it stopped kept in r_run, which holds everything one species leaves to the next. Called again with the same r_run it
// goes on where it stopped, so the tiles come out as one call makes them.
bool VegetationField3D::_place_run(const PlaceSetup &p_setup, const Rect2i &p_tiles, bool p_halo, LocalVector<TileOut> &r_tiles, const VegetationObstacles *p_rocks, PlaceRun &r_run, uint64_t p_deadline_usec) const {
	const VegetationObstacles &rocks = p_rocks ? *p_rocks : p_setup.obstacles;
	const int species_count = p_setup.species.size();
	const float ts = p_setup.tile_size;
	const Rect2 &rect = p_setup.rect;
	TerrainDataMap3D *map = p_setup.map;
	if (!r_run.started) {
		r_run.started = true;
		r_tiles.resize(p_tiles.size.x * p_tiles.size.y);
		for (int i = 0; i < int(r_tiles.size()); i++) {
			TileOut &t = r_tiles[i];
			t.tile = p_tiles.position + Vector2i(i % p_tiles.size.x, i / p_tiles.size.x);
			t.species.resize(species_count);
		}
		// Frost-sorted ground's producer (RockField3D), when one is registered.
		if (const LocalVector<WorldFrostSortedProvider *> *fl = WorldContracts::frost_sorted_providers_list(); fl && !fl->is_empty()) {
			r_run.frost_ground = WorldContracts::ground();
		}
	}
	// The climate's bare share (WorldContracts::climate_bare_share_at) on 32 m cells: it follows the climate map's
	// slow change, the patches themselves come from bare_patch at each plant.
	HashMap<Vector2i, float> &bare_cells = r_run.bare_cells;
	// The July mean on the same cells (WorldContracts::climate_july_at at the cell's ground), for the cover's cold stature.
	HashMap<Vector2i, float> &july_cells = r_run.july_cells;
	const WorldGround *frost_ground = r_run.frost_ground;
	const WorldFrostSortedBatch frost_batch; // (the producer keeps the climate and fall lines over this placement)
	const Rect2 core(Vector2(p_tiles.position) * ts, Vector2(p_tiles.size) * ts);
	// Footprints of placed plants and the crowns placed so far, in hash grids.
	const float grid_cell = p_setup.grid_cell;
	HashMap<Vector2i, LocalVector<int>> &grid = r_run.grid;
	LocalVector<Placed> &placed = r_run.placed;
	LocalVector<Crown> &local_crowns = r_run.local_crowns;
	HashMap<Vector2i, LocalVector<int>> &local_crown_grid = r_run.local_crown_grid;
	LocalVector<Deadwood> &local_deadwood = r_run.local_deadwood; // Logs placed so far (and the canopy field's, through _deadwood_at()).
	HashMap<Vector2i, LocalVector<int>> &local_deadwood_grid = r_run.local_deadwood_grid;
	const float crown_reach = p_setup.crown_max * 1.4f;
	if (!r_run.known_seeded && !p_setup.known.is_empty()) {
		r_run.known_seeded = true;
		// Surveyed plants (docs/ideas/survey-terrain.md, item 2): every one within the placement's reach goes into the
		// footprint grid before any species, so every generated plant, of their own species too, keeps off them.
		float halo = 0.0f;
		for (const PlaceSpecies &ps : p_setup.species) {
			halo = MAX(halo, ps.halo);
		}
		const Rect2 reach = core.grow(halo + p_setup.max_footprint);
		for (const PlaceSetup::Known &k : p_setup.known) {
			if (!reach.has_point(k.xz) || p_setup.removed_at(k.xz, k.species)) {
				continue;
			}
			Placed pk;
			pk.xz = k.xz;
			pk.footprint = p_setup.species[k.species].footprint;
			pk.species = k.species;
			pk.known = true;
			placed.push_back(pk);
			grid[Vector2i(int(Math::floor(k.xz.x / grid_cell)), int(Math::floor(k.xz.y / grid_cell)))].push_back(placed.size() - 1);
		}
	}
	// Leaf drift (_litter_drift), cached on DRIFT_CELL cells as the litter species ask for it (they come after the trees
	// and logs, so those are placed by then).
	HashMap<Vector2i, float> &drift_cache = r_run.drift_cache;
	auto drift_at = [&](const Vector2 &p_xz) -> float {
		const Vector2i k(int(Math::floor(p_xz.x / DRIFT_CELL)), int(Math::floor(p_xz.y / DRIFT_CELL)));
		if (const float *c = drift_cache.getptr(k)) {
			return *c;
		}
		const Vector2 at((k.x + 0.5f) * DRIFT_CELL, (k.y + 0.5f) * DRIFT_CELL);
		const float d = _litter_drift(map, rocks, local_crown_grid, local_crowns, local_deadwood_grid, local_deadwood, p_setup.other, at, p_setup.wind_dir);
		drift_cache.insert(k, d);
		return d;
	};
	const Image *mask = p_setup.mask_img.ptr();
	auto mask_at = [&](const Vector2 &p_xz, int p_channel) -> float {
		if (!mask || mask->is_empty() || !p_setup.mask_rect.has_point(p_xz)) {
			return 1.0f;
		}
		const Vector2 uv = (p_xz - p_setup.mask_rect.position) / p_setup.mask_rect.size;
		const float fx = uv.x * mask->get_width() - 0.5f;
		const float fy = uv.y * mask->get_height() - 0.5f;
		const int x0 = CLAMP(int(Math::floor(fx)), 0, mask->get_width() - 1);
		const int y0 = CLAMP(int(Math::floor(fy)), 0, mask->get_height() - 1);
		const int x1 = MIN(x0 + 1, mask->get_width() - 1);
		const int y1 = MIN(y0 + 1, mask->get_height() - 1);
		const float ax = CLAMP(fx - Math::floor(fx), 0.0f, 1.0f);
		const float ay = CLAMP(fy - Math::floor(fy), 0.0f, 1.0f);
		const Color c = mask->get_pixel(x0, y0).lerp(mask->get_pixel(x1, y0), ax).lerp(mask->get_pixel(x0, y1).lerp(mask->get_pixel(x1, y1), ax), ay);
		return c[p_channel];
	};
	const int map_tx0 = int(Math::floor(rect.position.x / ts));
	const int map_tz0 = int(Math::floor(rect.position.y / ts));
	const int map_tx1 = int(Math::ceil((rect.position.x + rect.size.x) / ts));
	const int map_tz1 = int(Math::ceil((rect.position.y + rect.size.y) / ts));

	// What a placed plant leaves to the later species: p_left, its tile's shared ground, and with p_take this run.
	auto leave_plant = [&](GroundTile *p_left, bool p_take, const Vector2 &p_from, const Placed &p_placed) {
		if (p_left) {
			p_left->plants.push_back({ p_from, p_placed });
		}
		if (!p_take) {
			return;
		}
		placed.push_back(p_placed);
		grid[Vector2i(int(Math::floor(p_placed.xz.x / grid_cell)), int(Math::floor(p_placed.xz.y / grid_cell)))].push_back(placed.size() - 1);
	};
	auto leave_tree = [&](GroundTile *p_left, bool p_take, const Vector2 &p_from, const Crown &p_crown) {
		if (p_left) {
			p_left->trees.push_back({ p_from, p_crown });
		}
		if (!p_take) {
			return;
		}
		local_crowns.push_back(p_crown);
		local_crown_grid[Vector2i(int(Math::floor(p_crown.xz.x / CROWN_CELL)), int(Math::floor(p_crown.xz.y / CROWN_CELL)))].push_back(local_crowns.size() - 1);
	};
	auto leave_wood = [&](GroundTile *p_left, bool p_take, const Vector2 &p_from, const Deadwood &p_wood) {
		if (p_left) {
			p_left->wood.push_back({ p_from, p_wood });
		}
		if (!p_take) {
			return;
		}
		local_deadwood.push_back(p_wood);
		deadwood_insert(local_deadwood_grid, p_wood, local_deadwood.size() - 1, DEADWOOD_CELL);
	};

	auto take_tile = [&](const GroundTile &p_tile, const Rect2 &p_reach) {
		for (const GroundTile::Plant &p : p_tile.plants) {
			if (p_reach.has_point(p.from)) {
				leave_plant(nullptr, true, p.from, p.placed);
			}
		}
		for (const GroundTile::Tree &p : p_tile.trees) {
			if (p_reach.has_point(p.from)) {
				leave_tree(nullptr, true, p.from, p.crown);
			}
		}
		for (const GroundTile::Wood &p : p_tile.wood) {
			if (p_reach.has_point(p.from)) {
				leave_wood(nullptr, true, p.from, p.wood);
			}
		}
	};

	const int first_species = r_run.next_species;
	const int first_tile = r_run.next_tile;
	for (int s = first_species; s < species_count; s++) {
		const PlaceSpecies &ps = p_setup.species[s];
		const Ref<PlantSpecies> &sp = ps.sp;
		if (sp.is_null()) {
			continue;
		}
		const int variants = MAX(1, ps.base_variants > 0 ? ps.base_variants : int(ps.meshes.size()));
		const Pattern &pat = ps.pattern;
		const float fp = ps.footprint;
		const Vector2 scale_range = sp->get_scale_range();
		const float align = sp->get_align_to_ground();
		const int reach = int(Math::ceil((fp + p_setup.max_footprint) / grid_cell));
		const bool shade_rule = sp->uses_shade();
		const bool conifer_rule = sp->uses_conifer();
		const bool litter_rule = sp->uses_litter();
		const bool drift_rule = sp->uses_litter_drift();
		const bool fairy_rule = sp->uses_fairy_ring();
		const bool high_water_rule = sp->uses_high_water();
		const bool bank_edge_rule = sp->uses_bank_edge();
		const bool dune_rule = sp->uses_dune() && p_setup.dunes;
		const bool coast_rule = sp->uses_coast();
		const bool field_rule = sp->uses_field_edge();
		const bool mobility_rule = sp->uses_sand_mobility();
		const bool burn_rule = sp->uses_burn_age();
		// Succession (WorldStand): the species' stage years and legacy kind; off the grid, old growth.
		const bool edge_rule = sp->uses_forest_edge();
		Vector2 edge_r;
		float edge_f = 0.0f;
		if (edge_rule) {
			sp->get_forest_edge_rule(edge_r, edge_f);
		}
		const bool stand_rule = !p_setup.stand_rules.is_empty() && sp->uses_stand();
		const bool browse_rule = sp->uses_browse();
		const bool rooting_rule = sp->uses_rooting();
		const Vector3 rooting_r = sp->get_rooting_rule();
		Vector2 stand_age_r, stand_kind_r;
		float stand_age_f = 0.0f, stand_kind_f = 0.0f;
		if (stand_rule) {
			sp->get_stand_rules(stand_age_r, stand_age_f, stand_kind_r, stand_kind_f);
		}
		const float burn_years = burn_rule ? 0.0f : _burn_recovery_of(sp.ptr());
		const bool burn_recovery = burn_years > 0.0f && !p_setup.burn.is_empty();
		const bool spring_rule = sp->uses_spring();
		const bool pool_rule = sp->uses_pool();
		const bool water_table_rule = sp->uses_water_table();
		const bool flow_rule = sp->uses_water_flow();
		// Nebkha shrubs grow on the sand they gathered; a pool's reeds on its wet sand; slack plants on the damp sand
		// over a dune slack's water table.
		const bool sand_plant = sp->uses_dune() || coast_rule || mobility_rule || spring_rule || pool_rule || water_table_rule || ps.nebkha_slot >= 0;
		if (coast_rule && !p_setup.coast) {
			continue; // Coast plants need a sea to measure from.
		}
		if (pool_rule && p_setup.pools.is_empty()) {
			continue; // Pool plants need pools to measure from.
		}
		const float pool_reach = pool_rule ? MAX(Math::abs(sp->get_rule_range(PlantSpecies::RULE_POOL_DISTANCE).x), Math::abs(sp->get_rule_range(PlantSpecies::RULE_POOL_DISTANCE).y)) + sp->get_rule_fade(PlantSpecies::RULE_POOL_DISTANCE) + 1.0f : 0.0f;
		const float canopy_r = sp->get_canopy_radius();
		// Plants that take no standing water (their water depth range ends at the surface): kept off open water.
		const bool dry_rooted = sp->get_rule_range(PlantSpecies::RULE_WATER_DEPTH).y + sp->get_rule_fade(PlantSpecies::RULE_WATER_DEPTH) <= 0.1f;
		// A dry-rooted plant that stands back from the water (its water distance starts past 1 m, after its fade, as the
		// floodplain trees' trunks do): the setback is checked on the water itself, as the open water is. The map's
		// distance is read from its cells: in the 3 km valley it said 11 m for trunks within 1 m of the river.
		const float wet_setback = dry_rooted ? sp->get_rule_range(PlantSpecies::RULE_WATER_DISTANCE).x - sp->get_rule_fade(PlantSpecies::RULE_WATER_DISTANCE) : 0.0f;
		const float range = ps.range;
		const bool is_log = ps.deadwood_reach > 0.0f;
		// The most a point can keep: the density, raised at rock feet (rock_foot).
		const float max_keep = sp->get_density() * p_setup.preview_density * (!p_setup.rocks_any ? 1.0f : sp->rock_foot_weight(0.0f));
		const PlantSpecies::DeadwoodRule dw_rule = is_log ? PlantSpecies::DEADWOOD_IGNORE : sp->get_deadwood_rule();
		const bool dw_near = dw_rule == PlantSpecies::DEADWOOD_ON || dw_rule == PlantSpecies::DEADWOOD_BESIDE;
		const float dw_band = sp->get_deadwood_band();
		const float halo = p_halo ? ps.halo : 0.0f;
		const int ht = int(Math::ceil(halo / ts));
		const int tx0 = MAX(p_tiles.position.x - ht, map_tx0);
		const int tz0 = MAX(p_tiles.position.y - ht, map_tz0);
		const int tx1 = MIN(p_tiles.position.x + p_tiles.size.x + ht, map_tx1);
		const int tz1 = MIN(p_tiles.position.y + p_tiles.size.y + ht, map_tz1);
		const Rect2 reach_rect = core.grow(halo);
		const bool nebkha_sp = ps.nebkha_slot >= 0;
		if (nebkha_sp && p_setup.nebkhas.is_empty()) {
			continue;
		}
		// A nebkha shrub's crown: its leaves' reach at unit scale (the mesh's footprint if it has none).
		float nebkha_unit = ps.spread;
		if (nebkha_sp && nebkha_unit <= 0.0f && !ps.meshes.is_empty() && ps.meshes[0].is_valid()) {
			const AABB ab = _rest_aabb(ps.meshes[0]);
			nebkha_unit = 0.5f * MAX(ab.size.x, ab.size.z);
		}
		LocalVector<Vector2> mound_xz;
		LocalVector<float> mound_h;
		// Colonnades (trees.md 5az): the tile's slots along its vanished logs, each with the log's direction, rank
		// (the whole row kept or dropped together by density) and key (one stilt height for the row).
		const bool row_sp = ps.colonnade.x > 0.0f && !nebkha_sp;
		LocalVector<Vector2> row_xz;
		LocalVector<Vector2> row_dir;
		LocalVector<float> row_rank;
		LocalVector<uint32_t> row_key;
		LocalVector<int> known_ix;

		// The halo's tiles in rows; a slice can stop before any of them (each tile starts its mounds and rows afresh,
		// and all a tile leaves to the next is in r_run).
		const int tiles_w = MAX(tx1 - tx0, 0);
		const int tiles_n = tiles_w * MAX(tz1 - tz0, 0);
		const int tile_from = s == first_species ? first_tile : 0;
		// Shared ground: first the tiles round this run's own are placed, or taken from the jobs that did, in any order;
		// then what each left is taken in rows, this run's own tiles placed in their turn, as one placement does it.
		const bool shared = r_run.ground && p_halo && _ground_shared(p_setup, s);
		const Rect2i halo_tiles(tx0, tz0, tiles_w, tiles_w > 0 ? tiles_n / tiles_w : 0);
		if (r_run.halo_species != s) {
			r_run.halo_species = s;
			r_run.halo_in = !shared;
			r_run.halo_tiles.resize(shared ? tiles_n : 0);
			for (const GroundTile *&t : r_run.halo_tiles) {
				t = nullptr;
			}
		}
		int step = tile_from;
		while (!r_run.halo_in || step < tiles_n) {
			if (p_deadline_usec && (s > first_species || step > first_tile || !r_run.halo_in) && OS::get_singleton()->get_ticks_usec() >= p_deadline_usec) {
				r_run.next_species = s;
				r_run.next_tile = step;
				return false;
			}
			int tile_k = step;
			bool claimed = false;
			GroundTile *left = nullptr;
			bool take = true; // What is placed goes to the later species of this run too.
			if (!r_run.halo_in) {
				tile_k = _ground_next(r_run, s, halo_tiles, p_tiles, reach_rect, ts, claimed);
				if (tile_k < 0) {
					r_run.halo_in = true;
					continue;
				}
				take = false;
			} else {
				step++;
			}
			if (shared) {
				if (const GroundTile *t = r_run.halo_tiles[tile_k]) {
					take_tile(*t, reach_rect);
					continue;
				}
				left = memnew(GroundTile);
				if (take) {
					claimed = r_run.ground->claim(s, Vector2i(tx0 + tile_k % tiles_w, tz0 + tile_k / tiles_w));
				}
			}
			{
				const int tz = tz0 + tile_k / tiles_w;
				const int tx = tx0 + tile_k % tiles_w;
				const Vector2i tile(tx, tz);
				const bool in_core = p_tiles.has_point(tile);
				TileOut *out = in_core ? &r_tiles[(tz - p_tiles.position.y) * p_tiles.size.x + (tx - p_tiles.position.x)] : nullptr;
				if (out) {
					out->species[s].xforms.resize(MAX(variants, int(ps.meshes.size())));
					out->species[s].customs.resize(MAX(variants, int(ps.meshes.size())));
				}
				const float shift = float(tile_hash(tx, tz, p_setup.seed, s) & 0xFFFFFF) / float(0x1000000);
				if (nebkha_sp) {
					// This species' mounds in the tile: their tops are its points.
					mound_xz.clear();
					mound_h.clear();
					const Rect2 tr(tx * ts, tz * ts, ts, ts);
					const int c0x = int(Math::floor(tr.position.x / NEBKHA_CELL)), c0z = int(Math::floor(tr.position.y / NEBKHA_CELL));
					const int c1x = int(Math::floor((tr.position.x + ts) / NEBKHA_CELL)), c1z = int(Math::floor((tr.position.y + ts) / NEBKHA_CELL));
					for (int cz = c0z; cz <= c1z; cz++) {
						for (int cx = c0x; cx <= c1x; cx++) {
							const LocalVector<int> *cell = p_setup.nebkha_grid.getptr(Vector2i(cx, cz));
							if (!cell) {
								continue;
							}
							for (int mi : *cell) {
								const Vector4 n = p_setup.nebkhas[mi];
								const Vector2 m(n.x, n.z);
								const uint32_t mh = hash_murmur3_one_float(n.x, hash_murmur3_one_float(n.z, uint32_t(p_setup.seed)));
								if (tr.has_point(m) && int(mh % uint32_t(p_setup.nebkha_count)) == ps.nebkha_slot) {
									mound_xz.push_back(m);
									mound_h.push_back(n.w);
								}
							}
						}
					}
				}
				if (row_sp) {
					// Colonnades: seedlings that came up in a row along a nurse log stand on stilts in that row once it
					// has rotted away (Harmon and Franklin 1989; Franklin et al. 1981). One candidate log a
					// COLONNADE_CELL cell: centre and bearing by the cell's hash, 45-100% of the longest log; slots every
					// spacing along it (a little jitter), a fifth left empty where a seedling died.
					row_xz.clear();
					row_dir.clear();
					row_rank.clear();
					row_key.clear();
					const Rect2 tr(tx * ts, tz * ts, ts, ts);
					const float half = 0.5f * ps.colonnade.y + ps.colonnade.x;
					const int c0x = int(Math::floor((tr.position.x - half) / COLONNADE_CELL)), c0z = int(Math::floor((tr.position.y - half) / COLONNADE_CELL));
					const int c1x = int(Math::floor((tr.position.x + ts + half) / COLONNADE_CELL)), c1z = int(Math::floor((tr.position.y + ts + half) / COLONNADE_CELL));
					for (int cz = c0z; cz <= c1z; cz++) {
						for (int cx = c0x; cx <= c1x; cx++) {
							const uint32_t key = tile_hash(cx, cz, p_setup.seed ^ 0x636f6c6e, s);
							auto u = [&](uint32_t p_salt) {
								return float(hash_murmur3_one_32(p_salt, key) & 0xFFFFFF) / float(0x1000000);
							};
							const Vector2 c((cx + u(1)) * COLONNADE_CELL, (cz + u(2)) * COLONNADE_CELL);
							const float ang = u(3) * Math::PI;
							const Vector2 d(Math::cos(ang), Math::sin(ang));
							const Vector2 side(-d.y, d.x);
							const float len = Math::lerp(0.45f, 1.0f, u(4)) * ps.colonnade.y;
							const int ns = MAX(2, int(len / ps.colonnade.x) + 1);
							const float rank = u(5);
							for (int k = 0; k < ns; k++) {
								const uint32_t kh = hash_murmur3_one_32(uint32_t(k), key);
								const float uk = float(kh & 0xFFFF) / 65535.0f;
								if (uk < 0.2f) {
									continue;
								}
								const float along = (k - 0.5f * (ns - 1)) * ps.colonnade.x + (float((kh >> 16) & 0xFF) / 255.0f - 0.5f) * 0.3f * ps.colonnade.x;
								const float lat = (float((kh >> 24) & 0xFF) / 255.0f - 0.5f) * 0.12f;
								const Vector2 q = c + d * along + side * lat;
								if (tr.has_point(q)) {
									row_xz.push_back(q);
									row_dir.push_back(d);
									row_rank.push_back(rank);
									row_key.push_back(key);
								}
							}
						}
					}
				}
				const uint32_t point_count = nebkha_sp ? mound_xz.size() : (row_sp ? row_xz.size() : pat.points.size());
				// This species' surveyed plants in the tile (docs/ideas/survey-terrain.md, item 2) come first, as points
				// that skip the density, suitability and spacing gates (they are measured) but take removals, the ground,
				// the crowns and the rest as placed plants do.
				known_ix.clear();
				if (!p_setup.known.is_empty() && !nebkha_sp && !row_sp && !is_log) {
					if (const LocalVector<int> *kt = p_setup.known_tiles.getptr(Vector2i(tx, tz))) {
						for (int ki : *kt) {
							if (p_setup.known[ki].species == s) {
								known_ix.push_back(ki);
							}
						}
					}
				}
				const uint32_t known_n = known_ix.size();
				for (uint32_t ii = 0; ii < known_n + point_count; ii++) {
					const bool known_pt = ii < known_n;
					const int ki = known_pt ? known_ix[ii] : -1;
					const uint32_t i = known_pt ? 0 : ii - known_n;
					Vector2 xz = known_pt ? p_setup.known[ki].xz : (nebkha_sp ? mound_xz[i] : (row_sp ? row_xz[i] : Vector2(tx * ts, tz * ts) + pat.points[i]));
					if (!rect.has_point(xz) || (!in_core && !reach_rect.has_point(xz))) {
						continue;
					}
					const Vector2 from = xz;
					// Ordered dither: a point survives where its (per-tile shifted) rank is below
					// the density there, so density changes smoothly and the pattern stays blue noise.
					const float rank = (known_pt || nebkha_sp) ? 0.0f : (row_sp ? row_rank[i] : Math::fmod(pat.ranks[i] + shift, 1.0f));
					if (!known_pt && rank >= max_keep) {
						continue;
					}
					if (!known_pt && ps.desert_shrub && p_setup.near_nebkha(xz)) {
						continue; // A mound's own shrub crowns it; the others keep off its flanks.
					}
					if (!known_pt && p_setup.known_complete && canopy_r > 0.0f && p_setup.known_area.has_point(xz)) {
						continue; // A complete survey lists every tree in its area: none is generated there.
					}
					Vector3 p3(xz.x, 0.0f, xz.y);
					float suit = known_pt ? 1.0f : sp->get_suitability(map, p3, false);
					if (!known_pt && suit > 0.0f) {
						// Sealed ground of a surveyed surface class map (docs/ideas/survey-terrain.md): no plant on asphalt.
						suit *= WorldContracts::ground()->plant_share_at(p3);
					}
					Vector2 bank_dir; // RULE_BANK_EDGE: over the drop, and how far ahead the edge is.
					float bank_face = 0.0f; // RULE_BANK_EDGE: the face's angle below the edge (radians).
					float bank_ahead = 0.0f;
					// Patches (clonal stands), except that a rock's foot is a patch of its own
					// for species that gather there: the patch weight is lifted towards 1 there.
					float rock_boost = 1.0f;
					if (suit > 0.0f && sp->has_patches()) {
						float pw = sp->get_patch_weight(p3);
						if (pw < 1.0f && sp->get_rock_foot() > 0.0f && !rocks.is_empty()) {
							const float reach = 4.0f * PlantSpecies::ROCK_FOOT_REACH;
							const float c = rocks.clearance(xz, reach);
							if (c < reach) {
								const float fall = Math::exp(-MAX(c, 0.0f) / PlantSpecies::ROCK_FOOT_REACH);
								pw = MAX(pw, 1.0f - Math::exp(-sp->get_rock_foot() * fall));
								rock_boost = sp->rock_foot_weight(c);
							}
						}
						suit *= pw;
					} else if (suit > 0.0f && sp->get_rock_foot() > 0.0f && !rocks.is_empty()) {
						const float reach = 4.0f * PlantSpecies::ROCK_FOOT_REACH;
						const float c = rocks.clearance(xz, reach);
						if (c < reach) {
							rock_boost = sp->rock_foot_weight(c);
						}
					}
					// What follows only lowers the suitability: a point its rank already rules out is done, before the
					// rules that read the terrain's generator or trace the ground round it (with room for rounding).
					// Leaf drifts read before the last crown or log are the exception: the first point to ask sets them.
					const bool ranked = !known_pt && !((litter_rule || drift_rule) && ps.canopy_after);
					const float most_keep = sp->get_density() * p_setup.preview_density * rock_boost * 1.001f;
					if (ranked && rank >= most_keep * suit) {
						continue;
					}
					float shade = 0.0f;
					const bool damp_rule = sp->is_stone_top() && sp->get_stone_top_damp() != 0.0f;
					if ((shade_rule || conifer_rule || damp_rule || range > 0.0f) && suit > 0.0f) {
						float conifer = 0.0f;
						shade = crown_shade(local_crown_grid, local_crowns, crown_reach, CROWN_CELL, xz, &conifer);
						if (p_setup.other) {
							// Both canopies stop light: transmissions multiply; the stand type is
							// each one's share of the cover.
							const Vector3 g(xz.x, 0.0f, xz.y);
							const float os = p_setup.other->get_shade_at(g);
							const float oc = p_setup.other->get_conifer_at(g);
							conifer = (shade + os) > 1e-4f ? (conifer * shade + oc * os) / (shade + os) : 0.0f;
							shade = 1.0f - (1.0f - shade) * (1.0f - os);
						}
						if (shade_rule) {
							suit *= sp->rule_weight(PlantSpecies::RULE_SHADE, shade);
						}
						if (conifer_rule) {
							suit *= sp->rule_weight(PlantSpecies::RULE_CONIFER, conifer);
						}
					}
					if (dune_rule && suit > 0.0f) {
						// Coastal dunes (TerrainGenerator3D): the dune's stability under marram, -1
						// off the dune sand (less than DUNE_SAND_MIN of it).
						const Vector3 dp(xz.x, 0.0f, xz.y);
						const float dune = p_setup.dunes->get_dune_height(dp) >= DUNE_SAND_MIN ? float(p_setup.dunes->get_dune_stability(dp)) : -1.0f;
						suit *= sp->rule_weight(PlantSpecies::RULE_DUNE, dune);
					}
					if (water_table_rule && suit > 0.0f) {
						// Dune slacks: the summer water table's depth under the ground (TerrainGenerator3D), 1000 off
						// the dune belt or without dunes.
						suit *= sp->rule_weight(PlantSpecies::RULE_WATER_TABLE, _water_table_at(p_setup.dunes, xz));
					}
					if (flow_rule && suit > 0.0f) {
						// Flowing water: rooted water plants keep to the slow margins (WorldWater.flow_at, read at setup).
						suit *= sp->rule_weight(PlantSpecies::RULE_WATER_FLOW, p_setup.flow_at(xz));
					}
					if (mobility_rule && suit > 0.0f) {
						// Desert sand seas: slip faces past 20 to 30 degrees avalanche and stay bare.
						float m = p_setup.mobility_at(xz);
						if (m >= 0.0f) {
							m = MAX(m, Math::smoothstep(20.0f, 30.0f, float(Math::rad_to_deg(map->get_slope_at(p3)))));
						}
						suit *= sp->rule_weight(PlantSpecies::RULE_SAND_MOBILITY, m);
					}
					if (spring_rule && suit > 0.0f) {
						// Oases: wetness round a desert spring (DesertSprings); -1 off the sand seas.
						suit *= sp->rule_weight(PlantSpecies::RULE_SPRING, p_setup.springs.at(xz));
					}
					if (pool_rule && suit > 0.0f) {
						// Round an oasis spring's pool: by the distance from its shore, negative in the water.
						suit *= sp->rule_weight(PlantSpecies::RULE_POOL_DISTANCE, p_setup.pool_distance(xz, MIN(pool_reach, 1000.0f)));
					}
					if (burn_rule && suit > 0.0f) {
						// Burnt ground: the burn presets by the years since (charred stems, fire moss, fireweed); -1 never burnt.
						suit *= sp->rule_weight(PlantSpecies::RULE_BURN_AGE, p_setup.burn_at(xz));
					} else if (burn_recovery && suit > 0.0f) {
						// Everything else thins on a fresh burn and closes in again over its own years.
						const float age = p_setup.burn_at(xz);
						suit *= age < 0.0f ? 1.0f : Math::smoothstep(0.0f, burn_years, age);
					}
					if (edge_rule && suit > 0.0f) {
						// Forest edges: metres from the canopy's edge, positive inside (the shrub mantle, edge trees).
						// No forest known (no canopy species here or in the canopy field): an interior rule (open-ended inside)
						// does nothing, an edge rule places nothing.
						const float e = p_setup.edge.is_empty() && edge_r.y >= 10000.0f ? edge_r.y : p_setup.edge_at(xz);
						suit *= edge_f <= 0.0f ? ((e >= edge_r.x && e <= edge_r.y) ? 1.0f : 0.0f) : Math::smoothstep(float(edge_r.x) - edge_f, float(edge_r.x), e) * (1.0f - Math::smoothstep(float(edge_r.y), float(edge_r.y) + edge_f, e));
					}
					if (stand_rule && suit > 0.0f) {
						const int sc = p_setup.stand_cell(xz);
						suit *= PlantSpecies::stand_weight(stand_age_r, stand_age_f, stand_kind_r, stand_kind_f, sc < 0 ? -1.0f : p_setup.stand_age[sc], sc < 0 ? 0 : int(p_setup.stand_kind[sc]));
					}
					if (browse_rule && suit > 0.0f) {
						// Deer browsing pressure (0 where none is known).
						suit *= sp->rule_weight(PlantSpecies::RULE_BROWSE, p_setup.browse_cell(p_setup.stand_cell(xz)));
					}
					if (rooting_rule && suit > 0.0f) {
						// Boar rooting: years since the soil was turned (-1 never).
						suit *= PlantSpecies::rooting_weight(rooting_r, p_setup.rooting_cell(p_setup.stand_cell(xz)));
					}
					if (!sand_plant && suit > 0.0f && !p_setup.sea_depth.is_empty()) {
						// Desert sand seas: only sand plants (RULE_SAND_MOBILITY) root in their loose sand; the rest
						// thin out as it deepens from 5 to 30 cm.
						suit *= 1.0f - Math::smoothstep(0.05f, 0.3f, p_setup.sea_depth_at(xz));
					}
					if (!sand_plant && suit > 0.0f && !p_setup.sand.is_empty()) {
						// Loose sand (beach, dune, sand sea): no soil to root in or to hold litter.
						suit *= 1.0f - CLAMP((p_setup.sand_at(xz) - 0.05f) / 0.25f, 0.0f, 1.0f);
					}
					if (coast_rule && suit > 0.0f) {
						// The tidal frame (salt marsh and shingle): height over the generator's sea, the
						// coast's exposure to waves and its beach mask, all from the geology source.
						const Vector3 cp(xz.x, 0.0f, xz.y);
						suit *= sp->rule_weight(PlantSpecies::RULE_TIDE_HEIGHT, float(p_setup.coast->get_height(cp)) - p_setup.sea_y);
						if (suit > 0.0f) {
							suit *= sp->rule_weight(PlantSpecies::RULE_COAST_EXPOSURE, float(p_setup.coast->get_coast_exposure_at(cp)));
						}
						if (suit > 0.0f) {
							suit *= sp->rule_weight(PlantSpecies::RULE_BEACH, float(p_setup.coast->get_beach_at(cp)));
						}
					}
					if (ranked && rank >= most_keep * suit) {
						continue;
					}
					if (!sand_plant && p_setup.coast && suit > 0.0f) {
						suit *= _salt_keep(p_setup.coast, p_setup.sea_y, xz);
					}
					if (litter_rule && suit > 0.0f) {
						float litter = crown_litter(local_crown_grid, local_crowns, p_setup.crown_max + p_setup.litter_reach, CROWN_CELL, xz, p_setup.litter_skew);
						if (p_setup.other) {
							litter = 1.0f - (1.0f - litter) * (1.0f - p_setup.other->get_litter_at(Vector3(xz.x, 0.0f, xz.y)));
						}
						// Leaf drifts: the wind piles what fell into hollows and against obstacles and sweeps crests.
						if (litter > 0.0f) {
							litter = MIN(litter * drift_at(xz), 1.0f);
						}
						suit *= sp->rule_weight(PlantSpecies::RULE_LITTER, litter);
					}
					if (drift_rule && suit > 0.0f) {
						suit *= sp->rule_weight(PlantSpecies::RULE_LITTER_DRIFT, drift_at(xz));
					}
					if (fairy_rule && suit > 0.0f) {
						// Meadow fairy rings (fairy_rings.h): the same rings the grass shows.
						const FairyRings::Hit fh = FairyRings::at(xz);
						suit *= sp->rule_weight(PlantSpecies::RULE_FAIRY_RING, fh.arc > 0.5f ? fh.distance : 1000.0f);
					}
					if (high_water_rule && suit > 0.0f) {
						// The last flood's mark (WorldWater.high_water_at): wrack strands along it, the grass below combed flat.
						const float ground = map->get_height_at(p3);
						const Vector4 hw = WorldContracts::water()->high_water_at(Vector3(xz.x, ground, xz.y));
						const bool known = hw.x > -1e20f && hw.y >= 0.0f;
						suit *= sp->rule_weight(PlantSpecies::RULE_HIGH_WATER, known ? ground - hw.x : 1000.0f);
						suit *= sp->rule_weight(PlantSpecies::RULE_FLOOD_AGE, known ? hw.y / 365.25f : 10000.0f);
					}
					if (ranked && rank >= most_keep * suit) {
						continue;
					}
					if (!known_pt && bank_edge_rule && suit > 0.0f) {
						// The top edge of a cut bank or scarp in the drawn ground: stood on it, facing the drop.
						const BankEdge edge = _ground_bank(r_run.ground, s, map, xz, !ps.face_slopes.is_empty());
						bank_dir = edge.dir;
						bank_ahead = edge.ahead;
						bank_face = edge.face;
						suit *= sp->rule_weight(PlantSpecies::RULE_BANK_EDGE, edge.drop);
						if (suit > 0.0f && bank_dir != Vector2()) {
							xz += bank_dir * bank_ahead;
							p3 = Vector3(xz.x, 0.0f, xz.y);
						}
					}
					if (!known_pt && ps.bare_cover && climate_bare && suit > 0.0f) {
						// Drylands: the climate's bare soil patches (WorldContracts::bare_patch), as the ground and sward.
						const Vector2i bc(int(Math::floor(xz.x / 32.0f)), int(Math::floor(xz.y / 32.0f)));
						const float *bp = bare_cells.getptr(bc);
						// (at the cell's ground: a cold summer's share follows the height, WorldContracts::bare_share_for_july)
						const Vector3 bc3((bc.x + 0.5f) * 32.0f, 0.0f, (bc.y + 0.5f) * 32.0f);
						const float bare_share = bp ? *bp : bare_cells.insert(bc, WorldContracts::climate_bare_share_at(Vector3(bc3.x, map ? map->get_height_at(bc3) : 0.0f, bc3.z)))->value;
						if (bare_share > 0.0f && WorldContracts::bare_patch(p3, bare_share) > 0.5f) {
							continue;
						}
					}
					if (!known_pt && ps.bare_cover && climate_bare && suit > 0.0f && frost_ground) {
						// Frost-sorted ground (WorldGround.frost_sorted_at: x the gate, y the stones' share): the churned fine
						// centres stay almost bare, the plants keep to the margins against the stone borders (WorldContracts::
						// sorted_keep, as GrassField3D's blades; docs/ideas/vegetation.md, "Cold summers and frost-sorted ground").
						const Vector2 fs = frost_ground->frost_sorted_at(Vector3(xz.x, map ? map->get_height_at(p3) : 0.0f, xz.y));
						if (fs.x > 0.0f) {
							const float roll = float(hash_murmur3_one_float(xz.x, hash_murmur3_one_float(xz.y, uint32_t(p_setup.seed) ^ 0x66726f73u)) & 0xFFFFFF) / float(0x1000000);
							if (roll >= Math::lerp(1.0f, WorldContracts::sorted_keep(float(fs.y)), float(fs.x))) {
								continue;
							}
						}
					}
					bool hay_stalk = false;
					if (!known_pt && ps.hay_cut && suit > 0.0f && GrassField3D::has_hay_meadows()) {
						// Mown with the hay meadow: its cut stalks until it grows back (or gone, with no cut meshes).
						const float md = GrassField3D::mown_days_at(Vector3(xz.x, 0.0f, xz.y));
						if (md >= 0.0f && md < HAY_REGROW) {
							if (int(ps.meshes.size()) < 2 * ps.base_variants) {
								continue;
							}
							hay_stalk = true;
						}
					}
					if (!known_pt && ps.graze_crop && !hay_stalk && suit > 0.0f && !p_setup.browse.is_empty()) {
						// Grazed (WorldStand browse, as GrassField3D's lawn: smoothstep(0.3, 0.8) of the pressure): most
						// herbs and flowering grasses bitten to the stubble, a few missed.
						const float g = Math::smoothstep(0.3f, 0.8f, p_setup.browse_at(xz));
						if (g > 0.0f) {
							const float roll = float(hash_murmur3_one_float(xz.x, hash_murmur3_one_float(xz.y, uint32_t(p_setup.seed) ^ 0x6772617au)) & 0xFFFFFF) / float(0x1000000);
							if (roll < 0.95f * g) {
								if (int(ps.meshes.size()) < 2 * ps.base_variants) {
									continue;
								}
								hay_stalk = true;
							}
						}
					}
					if (sp->get_mask_channel() >= 0 && suit > 0.0f) {
						const float m = CLAMP(mask_at(xz, sp->get_mask_channel()), 0.0f, 1.0f);
						suit *= sp->is_mask_invert() ? 1.0f - m : m;
					}
					if (suit > 0.0f && !p_setup.exclusions.is_empty()) {
						// A keep-out area (WorldExclusion3D): plants thin out over its fade and stop inside.
						suit *= 1.0f - p_setup.exclusions.keep_out(xz);
					}
					if (suit > 0.0f && p_setup.biome_channel >= 0) {
						// The biome map: this field's share of the painted biomes here.
						suit *= biome_share_at(p_setup.biome_img.ptr(), p_setup.biome_rect, xz, p_setup.biome_channel);
					}
					// An uprooted tree's root pit stays bare soil: no plant but the log itself.
					if (!known_pt && suit > 0.0f && !is_log && (deadwood_pit(local_deadwood_grid, local_deadwood, xz, DEADWOOD_CELL) || (p_setup.other && p_setup.other->_pit_at(xz)))) {
						continue;
					}
					// Fallen wood (docs/ideas/forest-floor.md, 6.6): off its footprint, on its upper
					// surface or along its side, by the species' rule.
					bool on_log = false;
					DeadwoodHit hit;
					if (!known_pt && dw_rule != PlantSpecies::DEADWOOD_IGNORE && suit > 0.0f) {
						const float dw_reach = dw_rule == PlantSpecies::DEADWOOD_BESIDE ? dw_band : 0.0f;
						// Beside: the nearest wood thick enough, past any sticks nearer.
						const float dw_min = dw_rule == PlantSpecies::DEADWOOD_BESIDE ? sp->get_deadwood_min_radius() : 0.0f;
						bool found = deadwood_nearest(local_deadwood_grid, local_deadwood, xz, dw_reach, DEADWOOD_CELL, hit, dw_min);
						if (p_setup.other) {
							found = p_setup.other->_deadwood_at(xz, dw_reach, hit, dw_min) || found;
						}
						if (dw_rule == PlantSpecies::DEADWOOD_AVOID) {
							if (found && hit.side < 0.0f) {
								suit = 0.0f;
							}
						} else if (!found) {
							suit = 0.0f;
						} else if (dw_rule == PlantSpecies::DEADWOOD_ON) {
							// The upper two thirds of its width, on logs thick enough.
							if (hit.side > -hit.radius / 3.0f || hit.radius < sp->get_deadwood_min_radius()) {
								suit = 0.0f;
							}
							on_log = true;
						} else {
							// Beside it: outside the log, and only by wood thick enough (honey fungus
							// by stumps and trunks, not twigs).
							if (hit.side < 0.0f || hit.radius < sp->get_deadwood_min_radius()) {
								suit = 0.0f;
							}
							// Only by wood lying on the ground: a trunk held up by its root plate or
							// branches has open ground under it, not a foot to grow along.
							if (hit.axis_y - hit.radius - map->get_height_at(p3) > DEADWOOD_BESIDE_GAP) {
								suit = 0.0f;
							}
							suit *= 1.0f - CLAMP(hit.side / dw_band, 0.0f, 1.0f);
							if (sp->is_deadwood_uphill() && suit > 0.0f) {
								// Leaves creeping downhill stop against its uphill side.
								const float slope = map->get_slope_at(p3);
								const float aspect = map->get_aspect_at(p3);
								const Vector2 downhill(Math::sin(aspect), Math::cos(aspect));
								const float uphill = -hit.across.dot(downhill);
								suit *= Math::lerp(1.0f, CLAMP(uphill * 2.0f, 0.0f, 1.0f), CLAMP(slope / Math::deg_to_rad(4.0f), 0.0f, 1.0f));
							}
						}
					} else if (dw_near && !known_pt) {
						suit = 0.0f;
					}
					// Wood feeders (PlantSpecies.deadwood_from_wood, honey fungus) come up from the wood
					// itself: their foot moves onto the log's side where it meets the ground, the
					// plant turned to face out of it (+X away from the wood).
					// The foot goes up the side to a bark crack about 20 cm over the litter (or the
					// log's widest girth on a thinner one), so the clump visibly roots in the wood.
					Vector2 wood_out;
					float wood_y = -1e9f;
					if (!known_pt && dw_rule == PlantSpecies::DEADWOOD_BESIDE && suit > 0.0f && sp->is_deadwood_from_wood() && hit.across != Vector2()) {
						const float ground = map->get_height_at(p3);
						const float lift = CLAMP(hit.axis_y - ground, 0.0f, WOOD_FEEDER_HEIGHT);
						const float dy = hit.axis_y - (ground + lift);
						const float reach = Math::sqrt(MAX(hit.radius * hit.radius - dy * dy, 0.0f)); // Out from the axis at that height.
						xz -= hit.across * (hit.side + hit.radius - reach + WOOD_FEEDER_INSET);
						p3 = Vector3(xz.x, 0.0f, xz.y);
						wood_out = hit.across;
						wood_y = hit.axis_y - dy;
						// Where the log carries its cracks and bark edges (tree_deadwood_features), the
						// clump bursts from the nearest one low on its side instead: from a drying check
						// or where the bark has peeled from the wood. None there on a log that has them:
						// no clump.
						Vector3 fp, fn;
						bool any = false;
						float best = 1e9f;
						const Vector3 at(xz.x, wood_y, xz.y);
						const float lo = 0.02f, hi = WOOD_FEEDER_HEIGHT + 0.12f;
						bool got = deadwood_feature_nearest(local_deadwood_grid, local_deadwood, at, WOOD_FEEDER_REACH, lo, hi, ground, DEADWOOD_CELL, fp, fn, any, best);
						if (p_setup.other) {
							Vector3 op, on;
							bool oany = false;
							if (p_setup.other->_deadwood_feature_at(at, WOOD_FEEDER_REACH, lo, hi, ground, op, on, oany)) {
								const float od = Vector2(op.x - at.x, op.z - at.z).length();
								if (!got || od < best) {
									fp = op;
									fn = on;
									got = true;
								}
							}
							any = any || oany;
						}
						if (got) {
							const Vector2 out2 = Vector2(fn.x, fn.z).normalized();
							xz = Vector2(fp.x, fp.z) - out2 * WOOD_FEEDER_INSET;
							p3 = Vector3(xz.x, 0.0f, xz.y);
							wood_out = out2;
							wood_y = fp.y;
						} else if (any) {
							suit = 0.0f;
						}
					}
					// Rocks as nurse objects: shelter and the rain running off them make their foot
					// moister, so species that like it gather there (PlantSpecies.rock_foot).
					suit *= rock_boost;
					// On stone tops (PlantSpecies.stone_top): only inside a stone's cap.
					bool on_top = false;
					Vector4 top_cap;
					Vector3 top_normal;
					if (!known_pt && suit > 0.0f && sp->is_stone_top()) {
						int ti = -1;
						const float c = p_setup.stone_tops.clearance(xz, 0.0f, nullptr, &ti);
						if (ti >= 0 && c < 0.0f) {
							on_top = true;
							top_cap = p_setup.stone_tops.items[ti];
							top_normal = ti < p_setup.stone_top_normals.size() ? p_setup.stone_top_normals[ti] : Vector3();
							if (damp_rule) {
								// How damp the top stays: tilted to the pole (north) it is shaded, low
								// over the ground it keeps the ground's humidity, beside taller stones
								// (on the sun's side most) or under a canopy it is out of the sun. High,
								// open, sun-facing tops dry out: hoary, yellow-olive cushions there
								// (Racomitrium, Grimmia), deep green ones in the damp. The measure is
								// the cap's, not the plant's, so a top reads as one or the other.
								const float aspect = top_normal.y > 0.1f ? -top_normal.z : 0.0f;
								const float low = 1.0f - Math::smoothstep(STONE_TOP_LOW, STONE_TOP_HIGH, float(top_cap.y) - map->get_height_at(Vector3(top_cap.x, 0.0f, top_cap.z)));
								const float shelter = p_setup.stone_tops.shelter(Vector2(top_cap.x, top_cap.z), float(top_cap.y), STONE_TOP_SHELTER_REACH);
								const float wet = 1.0f * aspect + 0.5f * low + 0.7f * shelter + 0.6f * shade;
								// One or the other per stone (a little jitter per cap, so the split is not a
								// contour line across the field).
								const uint32_t ch = hash_murmur3_one_float(float(top_cap.x), hash_murmur3_one_float(float(top_cap.z)));
								const float jitter = 0.1f * (float(ch & 0xffff) / 65535.0f - 0.5f);
								const float damp = wet + jitter >= STONE_TOP_DAMP_SPLIT ? 1.0f : 0.0f;
								suit *= sp->stone_top_damp_weight(damp);
							}
							if (sp->has_stone_top_water()) {
								// The top's height over the water: in a stream the surface is the bed under
								// the stone plus the map's water depth there; on the bank, its height over the
								// ground plus a quarter of the way to the water (banks rise about 1 in 4), so
								// a stone at the edge sits in the splash and flood band and one up the bank
								// does not. Aquatic mosses keep under and just over the surface, dry-ground
								// mosses above the flood line (Scarlett and O'Hare 2006).
								const Vector3 cap3(top_cap.x, 0.0f, top_cap.z);
								const float bed = map->get_height_at(cap3);
								const float depth = map->get_water_depth_at(cap3);
								const float over = depth > 0.0f ? float(top_cap.y) - (bed + depth) : float(top_cap.y) - bed + 0.25f * MAX(map->get_water_distance_at(cap3), 0.0f);
								suit *= sp->stone_top_water_weight(over);
							}
						} else {
							suit = 0.0f;
						}
					}
					// Crevice plants: only in the fine soil caught between stones (PlantSpecies.stone_gap).
					if (suit > 0.0f && sp->get_stone_gap() > 0.0f) {
						const float gap_reach = 6.0f * PlantSpecies::STONE_GAP_REACH;
						float first = 1e6f;
						const float second = rocks.is_empty() ? 1e6f : rocks.second_clearance(xz, gap_reach, &first);
						suit *= sp->stone_gap_weight(first, second);
					}
					// Worn paths: the plants thin out towards the trodden line by their resistance
					// (PlantSpecies.trample_resistance), the ones left shorter. Trees, logs and the
					// plants on stones and logs stand clear of the feet.
					float trodden = 1.0f;
					if (!known_pt && suit > 0.0f && !p_setup.paths.is_empty() && canopy_r <= 0.0f && !is_log && !on_top && !on_log && sp->get_trample_resistance() > 0.0f) {
						const float passes = p_setup.paths.passes_at(xz);
						suit *= sp->trample_cover(passes);
						trodden = sp->trample_scale(passes);
					}
					// Field margins (PlantSpecies field_edge_range): arable weeds in the headland and the
					// uncropped strip, verge plants by the hedge; no fields, no margin plants.
					if (!known_pt && field_rule && suit > 0.0f) {
						const float reach = MAX(Math::abs(sp->get_rule_range(PlantSpecies::RULE_FIELD_EDGE).x), Math::abs(sp->get_rule_range(PlantSpecies::RULE_FIELD_EDGE).y)) + sp->get_rule_fade(PlantSpecies::RULE_FIELD_EDGE) + 1.0f;
						suit *= p_setup.crop_fields.is_empty() ? 0.0f : sp->rule_weight(PlantSpecies::RULE_FIELD_EDGE, p_setup.crop_fields.edge_distance(xz, MIN(reach, 1000.0f)));
					}
					// Crop fields: nothing else grows in them (the margins are outside), but for the
					// margin plants that keep to the field's edge.
					if (!known_pt && suit > 0.0f && !field_rule && !p_setup.crop_fields.is_empty() && !on_top && p_setup.crop_fields.contains(xz)) {
						suit = 0.0f;
					}
					const float keep = sp->get_density() * p_setup.preview_density * suit;
					if (!known_pt && rank >= keep) {
						continue;
					}
					// Rocks: no stem inside one. A tree's trunk foot clears it, a log its whole
					// length, a ground plant its stem; leaves may lean over the rock.
					if (!known_pt && !rocks.is_empty() && !on_top) {
						const float om = is_log ? ps.deadwood_reach : (canopy_r > 0.0f ? ps.stem_foot * MAX(scale_range.x, scale_range.y) : 0.0f) + OBSTACLE_MARGIN;
						if (rocks.blocks(xz, om)) {
							continue;
						}
					}
					// Openings in the ground (cave mouths): the terrain is cut away there, so no stem
					// stands in one or at its edge, and no log lies over it.
					if (!known_pt && !p_setup.holes.is_empty() && p_setup.holes.at(Vector3(xz.x, map->get_height_at(Vector3(xz.x, 0.0f, xz.y)), xz.y), is_log ? ps.deadwood_reach : OBSTACLE_MARGIN)) {
						continue;
					}
					// Stems: ground plants keep out of the trunks' feet (flare and root ridges), this
					// field's and the canopy field's; other woody species keep their footprints.
					if (!known_pt && canopy_r <= 0.0f && !is_log && (stem_in(local_crown_grid, local_crowns, xz, STEM_MARGIN, CROWN_CELL) || (p_setup.other && p_setup.other->_in_stem(xz, STEM_MARGIN)))) {
						continue;
					}
					if (!p_setup.removals.is_empty() && p_setup.removed_at(xz, s)) {
						continue; // Taken away (add_plant_removal).
					}
					// Footprints of earlier species.
					bool blocked = false;
					const Vector2i gc(int(Math::floor(xz.x / grid_cell)), int(Math::floor(xz.y / grid_cell)));
					for (int dz = -reach; dz <= reach && !blocked && !known_pt; dz++) {
						for (int dx = -reach; dx <= reach && !blocked; dx++) {
							const LocalVector<int> *bucket = grid.getptr(gc + Vector2i(dx, dz));
							if (!bucket) {
								continue;
							}
							for (int idx : *bucket) {
								const Placed &o = placed[idx];
								if ((o.species == s && !o.known) || (o.deadwood && dw_near) || o.top != on_top) {
									continue;
								}
								const float min_d = fp + o.footprint;
								if (o.xz.distance_squared_to(xz) < min_d * min_d) {
									blocked = true;
									break;
								}
							}
						}
					}
					if (blocked) {
						continue;
					}
					// The plant's transform: on the ground, tilted towards its normal, random yaw and size.
					const float r = (known_pt || nebkha_sp || row_sp) ? float(hash_murmur3_one_float(xz.x, hash_murmur3_one_float(xz.y)) & 0xFFFFFF) / float(0x1000000) : pat.randoms[i];
					float scale = known_pt ? p_setup.known[ki].scale : Math::lerp(float(scale_range.x), float(scale_range.y), Math::fmod(r * 104729.0f, 1.0f)) * trodden;
					if (!known_pt && nebkha_sp && nebkha_unit > 0.0f) {
						// The shrub that built the mound: its crown about NEBKHA_CROWN of the mound's radius.
						scale = NEBKHA_CROWN * NEBKHA_RADIUS * mound_h[i] / nebkha_unit * Math::lerp(0.9f, 1.1f, r);
					}
					// At a rock's foot: leaves must not pass into the rock. A plant reaching in over it
					// grows smaller and leans away, as plants pressed against a boulder do.
					float rock_fit = 1.0f;
					Vector2 rock_away;
					if (!known_pt && canopy_r <= 0.0f && !is_log && !on_log && !on_top && ps.spread > 0.0f && !rocks.is_empty()) {
						const float reach = ps.spread * scale;
						const float c = rocks.clearance(xz, reach, &rock_away);
						// Crevice plants arch their leaves out over the stones they root between.
						const float overhang = ROCK_OVERHANG + CREVICE_OVERHANG * sp->get_stone_gap();
						if (c + overhang < reach) {
							rock_fit = (c + overhang) / reach;
							if (rock_fit < ROCK_FIT_MIN) {
								// Crevice plants live pressed between stones: the smallest fit, not none.
								if (sp->get_stone_gap() <= 0.0f) {
									continue;
								}
								rock_fit = ROCK_FIT_MIN;
							}
						}
					}
					// On a stone top: the plant stays on its cap, a cushion only a little over the rim
					// (STONE_TOP_OVERHANG); smaller to fit, or none where even ROCK_FIT_MIN of it would not.
					if (on_top && ps.spread > 0.0f) {
						const float room = float(top_cap.w) - Vector2(xz.x - float(top_cap.x), xz.y - float(top_cap.z)).length() + STONE_TOP_OVERHANG;
						const float reach = ps.spread * scale;
						if (room < reach) {
							rock_fit = room / reach;
							if (rock_fit < ROCK_FIT_MIN) {
								continue;
							}
						}
					}
					if (!known_pt) { // (a surveyed plant is in the grid from the start)
						leave_plant(left, take, from, { xz, fp, s, is_log, on_top });
					}
					scale *= rock_fit;
					// A stand's margin: smaller plants leaning out to the open (PlantSpecies.margin_*).
					float margin = 0.0f;
					Vector2 margin_out;
					if (!known_pt && sp->get_margin_width() > 0.0f) {
						margin = sp->margin_at(sp->get_patch_depth(p3, &margin_out));
						scale *= Math::lerp(1.0f, sp->get_margin_scale(), margin);
					}
					if (!known_pt && burn_recovery && canopy_r <= 0.0f) {
						// Regrowth on burnt ground is young and short (docs/ideas/vegetation.md, "Burnt ground and
						// regrowth"): resprouts a few centimetres high in the first months, a tenth of the plant's size,
						// growing to full over its recovery years as the stand closes in.
						const float age = p_setup.burn_at(xz);
						if (age >= 0.0f) {
							scale *= Math::lerp(0.1f, 1.0f, Math::smoothstep(0.0f, burn_years, age));
						}
					}
					if (!known_pt && ps.bare_cover && climate_bare) {
						// A cold summer keeps the cover low (the same rule as its cold bare share, WorldContracts::
						// bare_share_for_july): tundra's plants grow a few centimetres high where July stays under 5 C,
						// prostrate and cushion forms, rising to a full meadow's height by about 11 C (the Arctic
						// bioclimate subzones' growth forms, Walker et al. 2005; Gould et al. 2003). As GrassField3D's blades.
						const Vector2i bc(int(Math::floor(xz.x / 32.0f)), int(Math::floor(xz.y / 32.0f)));
						const float *jp = july_cells.getptr(bc);
						if (!jp) {
							const Vector3 bc3((bc.x + 0.5f) * 32.0f, 0.0f, (bc.y + 0.5f) * 32.0f);
							jp = &july_cells.insert(bc, WorldContracts::climate_july_at(Vector3(bc3.x, map ? map->get_height_at(bc3) : 0.0f, bc3.z)))->value;
						}
						scale *= WorldContracts::stature_for_july(*jp);
					}
					if (canopy_r > 0.0f) {
						Crown crown = { xz, canopy_r * scale, sp->get_canopy_opacity(), ps.canopy_top * scale, sp->is_canopy_conifer() ? 1.0f : 0.0f, ps.stem_foot * scale, ps.canopy_base * scale };
						if (known_pt && p_setup.known[ki].crown > 0.0f) {
							crown.radius = p_setup.known[ki].crown; // measured
						}
						crown.species = s;
						crown.scale = scale;
						crown.y = map->get_height_at(p3) + _relief_y(p3);
						leave_tree(left, take, from, crown);
						if (out) {
							out->crowns.push_back(crown);
						}
					}
					if (!out && !is_log) {
						continue; // Placed only for the plants of the tiles asked for.
					}
					// Floating plants sit on the water surface, level, over the ground below it;
					// plants on a log on its upper surface, tilted with it.
					const bool floats = sp->is_floating();
					// On a log: on the moss that covers its upper side, not on the bare wood under it
					// (the trees' moss shell stands up to 1.1 to 2.5 cm proud of the bark, section 5c of
					// trees.md), so cushions and seedlings are not swallowed by it.
					// On the drawn ground: the heightfield plus Landscape3D's bank and cliff relief (WorldGround.relief_at).
					float y = on_log ? hit.top + DEADWOOD_MOSS_LIFT / MAX(hit.normal.y, 0.5f) : map->get_height_at(p3) + (floats ? map->get_water_depth_at(p3) : _relief_y(p3));
					if (wood_y > -1e8f) {
						y = wood_y; // On the wood's side (above).
					} else if (!on_log && !floats && dry_rooted && WorldContracts::water()->height_at(Vector3(xz.x, y, xz.y)) > y - DRY_ROOT_MARGIN) {
						// Not rooted in open water (WorldWater: a river's surface is there only over its wetted channel). The
						// data map's water depth and distance come from its cells, which can be wider than a stream (12 m
						// over a 10 m river in a 3 km valley map): willow saplings stood in the channel.
						continue;
					}
					if (!on_log && !floats && wood_y <= -1e8f && wet_setback > 1.0f && wet_setback < 64.0f && _water_within(xz, y, wet_setback)) {
						continue;
					}
					const float slope = floats ? 0.0f : map->get_slope_at(p3);
					const float aspect = map->get_aspect_at(p3);
					Vector3 normal = on_log ? hit.normal : Vector3(Math::sin(aspect) * Math::sin(slope), Math::cos(slope), Math::cos(aspect) * Math::sin(slope));
					if (on_top) {
						const Vector2 off(xz.x - top_cap.x, xz.y - top_cap.z);
						if (top_normal.y > 0.1f) {
							// A measured cap (stone_top_normals): the plane through its point, as flat
							// as the caller found the stone's surface there.
							y = float(top_cap.y) - (top_normal.x * off.x + top_normal.z * off.y) / top_normal.y - STONE_TOP_SINK;
							normal = top_normal;
						} else {
							// Otherwise a dome of the cap's radius (a stone's top is rounded): set down
							// its curve from the highest point and tilted with it.
							const float rr = MAX(float(top_cap.w), 0.01f);
							const float t = MIN(off.length() / rr, 1.0f);
							y = float(top_cap.y) - 0.5f * rr * t * t - STONE_TOP_SINK;
							normal = Vector3(off.x / rr, 1.0f, off.y / rr).normalized();
						}
					}
					const Vector3 up = Vector3(0, 1, 0).lerp(normal, align).normalized();
					Basis b;
					const Vector3 axis = Vector3(0, 1, 0).cross(up);
					if (axis.length_squared() > 1e-10f) {
						b = Basis(axis.normalized(), Math::acos(CLAMP(up.y, -1.0f, 1.0f)));
					}
					float yaw = sp->is_random_yaw() ? Math::fmod(r * 7919.0f, 1.0f) * Math::TAU : 0.0f;
					const Vector2 downhill(Math::sin(aspect), Math::cos(aspect));
					int bank_variant = -1;
					if (!ps.bank_slopes.is_empty()) {
						// A bank tree: the variant grown on the slope nearest this ground's, ties
						// broken by the plant's own random number.
						float best = 1e9f;
						const int nv = ps.bank_slopes.size();
						const int start = MIN(int(r * nv), nv - 1);
						for (int k = 0; k < nv; k++) {
							const int vi = (start + k) % nv;
							const float d = Math::abs(ps.bank_slopes[vi] - slope);
							if (d < best - 1e-4f) {
								best = d;
								bank_variant = vi;
							}
						}
					}
					if (bank_dir != Vector2() && !ps.face_slopes.is_empty() && bank_face > 0.0f) {
						// Bank roots: the variant grown on the face angle nearest this face's, ties broken by the plant's random number.
						float best = 1e9f;
						const int nv = ps.face_slopes.size();
						const int start = MIN(int(r * nv), nv - 1);
						for (int k = 0; k < nv; k++) {
							const int vi = (start + k) % nv;
							const float d = Math::abs(ps.face_slopes[vi] - bank_face);
							if (d < best - 1e-4f) {
								best = d;
								bank_variant = vi;
							}
						}
					}
					int flood_variant = -1;
					Vector2 flood_flow;
					if (!ps.flood_marks.is_empty() && WorldContracts::water() && WorldContracts::water()->has_provider()) {
						// Flood-marked trees (TreeGenerator.flood_height, trees.md 5av): the variant whose silt line is
						// nearest the last flood's mark over this ground (WorldWater.high_water_at: its peak above the
						// ground, then its age), turned with mesh +X down the peak's flow so the line rides higher on the
						// upstream face; with no mark here (or one under 10 cm) an unflooded variant. With no water
						// producer at all the variants stay as drawn (their marks are then the generator's own).
						const float ground = map ? map->get_height_at(Vector3(xz.x, 0.0f, xz.y)) : y;
						const Vector4 hw = WorldContracts::water()->high_water_at(Vector3(xz.x, ground, xz.y));
						const bool known = hw.x > -1e20f && hw.y >= 0.0f && hw.x - ground > 0.1f;
						const float want_h = known ? hw.x - ground : 0.0f;
						const float want_y = known ? hw.y / 365.25f : -1.0f;
						const int nv = ps.flood_marks.size();
						const int start = MIN(int(Math::fmod(r * 2903.0f, 1.0f) * nv), nv - 1);
						float best = 1e9f;
						for (int k = 0; k < nv; k++) {
							const int vi = (start + k) % nv;
							const Vector2 fm = ps.flood_marks[vi];
							if ((fm.x > 0.0f) != known) {
								continue;
							}
							// 30 cm of line weighs as much as 1.5 years of fading.
							const float d = known ? Math::abs(fm.x - want_h) / 0.3f + Math::abs(fm.y - want_y) / 1.5f : 0.0f;
							if (d < best - 1e-4f) {
								best = d;
								flood_variant = vi;
							}
						}
						if (flood_variant >= 0 && known) {
							flood_flow = Vector2(hw.z, hw.w);
						}
					}
					if (bank_dir != Vector2()) {
						// A sod lip (RULE_BANK_EDGE): mesh +X out over the drop, a little scatter along the edge.
						yaw = Math::atan2(-bank_dir.y, bank_dir.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 0.2f;
					} else if (wood_out != Vector2()) {
						yaw = Math::atan2(-wood_out.y, wood_out.x);
					} else if (flood_flow.length_squared() > 1e-6f) {
						// Its silt line is higher on mesh -X (the upstream face, where the flood piled against it).
						const Vector2 fd = flood_flow.normalized();
						yaw = Math::atan2(-fd.y, fd.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 0.3f;
					} else if (bank_variant >= 0 && !ps.bank_slopes.is_empty() && ps.bank_slopes[bank_variant] > 1e-3f && slope > 1e-3f) {
						// Its ground falls towards mesh +Z: turn +Z downhill.
						yaw = Math::atan2(downhill.x, downhill.y);
					} else if (ps.fall_downhill && slope > 1e-3f) {
						// Carried down by an avalanche (the trees module, trees.md 5bh): mesh +X down the fall line.
						yaw = Math::atan2(-downhill.y, downhill.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 2.0f * ps.fall_scatter;
					} else if (ps.fall_dir != Vector2()) {
						// Thrown by one storm (the trees module, trees.md 5am): mesh +X along the storm's track, each
						// tree turned by the gusts and its neighbours within fall_scatter.
						yaw = Math::atan2(-ps.fall_dir.y, ps.fall_dir.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 2.0f * ps.fall_scatter;
					} else if (ps.fall_water > 0.0f && map && Math::fmod(r * 3571.0f, 1.0f) < ps.fall_water) {
						// Felled by beavers (the trees module, trees.md 5au): most fall toward the water, the beaver
						// having cut from the water side. +X down the water distance, about 30 degrees either way.
						const float e = 1.5f;
						const Vector2 grad(map->get_water_distance_at(Vector3(xz.x + e, 0.0f, xz.y)) - map->get_water_distance_at(Vector3(xz.x - e, 0.0f, xz.y)),
								map->get_water_distance_at(Vector3(xz.x, 0.0f, xz.y + e)) - map->get_water_distance_at(Vector3(xz.x, 0.0f, xz.y - e)));
						if (grad.length_squared() > 1e-8f) {
							const Vector2 to_water = -grad.normalized();
							yaw = Math::atan2(-to_water.y, to_water.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 1.05f;
						}
					} else if (ps.wind_flag && p_setup.wind_dir != Vector2()) {
						// Flagged by the prevailing wind: mesh +X downwind, a little scatter (eddies
						// round the land turn it locally).
						yaw = Math::atan2(-p_setup.wind_dir.y, p_setup.wind_dir.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 0.3f;
					} else if (sp->is_follow_flow() && slope > 1e-3f) {
						// Downstream: water runs downhill, so +X along the fall line (a little scatter,
						// as shoots splay in the eddies behind a stone).
						const Vector2 down(Math::sin(aspect), Math::cos(aspect));
						yaw = Math::atan2(-down.y, down.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 0.5f;
					}
					if (ps.open_side != Vector2() && wood_out == Vector2() && !p_setup.edge.is_empty()) {
						// An edge tree (mesh meta tree_open_side): that side turned down the edge distance, towards the
						// open, within about 30 degrees (light reaches an edge tree over a wide arc; within 15 degrees a run of
						// edge trees read as one tree repeated).
						const Vector2 open = p_setup.edge_open(xz);
						if (open != Vector2()) {
							yaw = Math::atan2(-open.y, open.x) - Math::atan2(-ps.open_side.y, ps.open_side.x) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 1.05f;
						}
					}
					if (row_sp) {
						// A colonnade tree: its stilts' tunnel (mesh +X) along the vanished log, either way round.
						const Vector2 d = row_dir[i];
						yaw = Math::atan2(-d.y, d.x) + ((hash_murmur3_one_32(row_key[i], uint32_t(i) * 2654435761u) & 1u) ? Math::PI : 0.0f) + (Math::fmod(r * 7919.0f, 1.0f) - 0.5f) * 0.12f;
					}
					b = b * Basis(Vector3(0, 1, 0), yaw);
					if (wood_out != Vector2()) {
						// Out of the bark: the clump's foot tips away from the wood, as it bursts
						// from a crack in the side and the stalks curve up to the light.
						const Vector3 lean_axis = Vector3(0, 1, 0).cross(Vector3(wood_out.x, 0.0f, wood_out.y)).normalized();
						b = Basis(lean_axis, Math::deg_to_rad(WOOD_FEEDER_LEAN_DEG)) * b;
					}
					if (margin > 0.0f && sp->get_margin_lean() > 0.0f && margin_out != Vector2()) {
						// Tip the plant's axis towards the open, about the horizontal axis across it.
						const Vector3 lean_axis = Vector3(0, 1, 0).cross(Vector3(margin_out.x, 0.0f, margin_out.y)).normalized();
						b = Basis(lean_axis, Math::deg_to_rad(sp->get_margin_lean()) * margin) * b;
					}
					if (rock_fit < 1.0f && !on_top) {
						const Vector3 lean_axis = Vector3(0, 1, 0).cross(Vector3(rock_away.x, 0.0f, rock_away.y)).normalized();
						b = Basis(lean_axis, Math::deg_to_rad(ROCK_LEAN_DEG) * (1.0f - rock_fit) / (1.0f - ROCK_FIT_MIN)) * b;
					}
					// Trodden: the plants left are pressed down and lie over, each its own way.
					const float trod = CLAMP((1.0f - trodden) / 0.55f, 0.0f, 1.0f);
					if (trod > 0.0f) {
						const float ta = Math::fmod(r * 6151.0f, 1.0f) * Math::TAU;
						b = Basis(Vector3(Math::cos(ta), 0.0f, Math::sin(ta)), Math::deg_to_rad(55.0f) * trod) * b;
					}
					b.scale(Vector3(scale, scale * (1.0f - 0.5f * trod), scale));
					int fire_variant = -1;
					if (!ps.fire_years.is_empty()) {
						// Trees grown for a fire (TreeGenerator.fire_years): on burnt ground the variant whose years
						// are nearest the ground's burn age (WorldFire.burn_age_at, the field's grid), off burns or
						// long after (past 1.5 times the oldest band) an unburnt one; ties by the tree's own number.
						// With bands (mesh meta "tree_fire_band", years from and to): the variant whose band holds the age,
						// an unburnt one past the last band.
						const float age = p_setup.burn.is_empty() ? -1.0f : p_setup.burn_at(xz);
						bool burnt = age >= 0.0f && age <= ps.fire_years_max * 1.5f;
						if (!ps.fire_bands.is_empty()) {
							burnt = false;
							for (const Vector2 &band : ps.fire_bands) {
								burnt = burnt || (band.y > band.x && age >= band.x && age < band.y);
							}
						}
						const int nv = ps.fire_years.size();
						const int start = MIN(int(r * nv), nv - 1);
						float best = 1e9f;
						for (int k = 0; k < nv; k++) {
							const int vi = (start + k) % nv;
							const float fy = ps.fire_years[vi];
							if ((fy >= 0.0f) != burnt) {
								continue;
							}
							if (burnt && !ps.fire_bands.is_empty() && !(age >= ps.fire_bands[vi].x && age < ps.fire_bands[vi].y)) {
								continue;
							}
							const float d = burnt ? Math::abs(fy - age) : 0.0f;
							if (d < best - 1e-4f) {
								best = d;
								fire_variant = vi;
							}
						}
					}
					if (!ps.strike_years.is_empty() && !(fire_variant >= 0 && ps.fire_years[fire_variant] >= 0.0f)) {
						// Struck trees (TreeGenerator.lightning_years, trees.md 5ax): under a recorded strike
						// (WorldStand.strike_age_at, copied in the setup) the struck variant nearest the strike's age, until
						// STRIKE_SHOWN years (8; then its scar has healed into the tree's own); otherwise never a struck one.
						const float sa = p_setup.strike_at(xz);
						const bool struck = sa >= 0.0f && sa <= 8.0f;
						const int nv = ps.strike_years.size();
						const int start = MIN(int(r * nv), nv - 1);
						float best = 1e9f;
						int pick = -1;
						for (int k = 0; k < nv; k++) {
							const int vi = (start + k) % nv;
							const float sy = ps.strike_years[vi];
							if ((sy >= 0.0f) != struck || (!ps.fire_years.is_empty() && vi < int(ps.fire_years.size()) && ps.fire_years[vi] >= 0.0f)) {
								continue;
							}
							const float d = struck ? Math::abs(sy - sa) : 0.0f;
							if (d < best - 1e-4f) {
								best = d;
								pick = vi;
							}
						}
						if (pick >= 0 && (struck || fire_variant < 0 || ps.strike_years[fire_variant] >= 0.0f)) {
							fire_variant = pick;
						}
					}
					if (flood_variant >= 0 && fire_variant < 0) {
						fire_variant = flood_variant;
					}
					if (!ps.browsed.is_empty()) {
						// Browsed trees (TreeGenerator.browse, trees.md 5az): where deer press (WorldStand.browse_at, the
						// setup's grid) a living tree is the browsed variant with the chance smoothstep(0.3, 0.8, pressure),
						// by its own number; elsewhere never one. Burnt and struck picks stay as they are.
						const int nv = ps.browsed.size();
						auto special = [&](int vi) {
							return (vi < int(ps.fire_years.size()) && ps.fire_years[vi] >= 0.0f) || (vi < int(ps.strike_years.size()) && ps.strike_years[vi] >= 0.0f);
						};
						const int cur = fire_variant >= 0 ? fire_variant : (bank_variant >= 0 ? bank_variant : MIN(int(r * variants), variants - 1));
						if (cur >= nv || !special(cur)) {
							const float pressure = p_setup.browse_at(xz);
							const bool want = pressure > 0.0f && Math::fmod(r * 4801.0f, 1.0f) < Math::smoothstep(0.3f, 0.8f, pressure);
							if (cur >= nv || bool(ps.browsed[cur]) != want) {
								const int start = MIN(int(Math::fmod(r * 3301.0f, 1.0f) * nv), nv - 1);
								for (int k = 0; k < nv; k++) {
									const int vi = (start + k) % nv;
									if (bool(ps.browsed[vi]) == want && !special(vi)) {
										fire_variant = vi;
										break;
									}
								}
							} else {
								fire_variant = cur;
							}
						}
					}
					if (row_sp && variants > 1) {
						// One log, one girth: every tree of a colonnade the same living variant (its stilt height), by the
						// log's key. Burnt, struck and browsed picks stay as they are.
						auto special = [&](int vi) {
							return (vi < int(ps.fire_years.size()) && ps.fire_years[vi] >= 0.0f) || (vi < int(ps.strike_years.size()) && ps.strike_years[vi] >= 0.0f) || (vi < int(ps.browsed.size()) && ps.browsed[vi]);
						};
						if (fire_variant < 0 || !special(fire_variant)) {
							const int start = int(hash_murmur3_one_32(0x726f77u, row_key[i]) % uint32_t(variants));
							for (int k = 0; k < variants; k++) {
								const int vi = (start + k) % variants;
								if (!special(vi)) {
									fire_variant = vi;
									break;
								}
							}
						}
					}
					int clone_variant = -1;
					if (ps.clone_scale > 0.0f && variants > 1) {
						// A clone (aspen, trees.md 5bf; Mitton and Grant 1996): every stem from one root system shares its
						// genotype, so its form, bark and leaf-out and autumn dates. The clones are jittered cells (a
						// Worley partition, so no straight edges show in autumn), each one variant.
						const Vector2 cq = xz / ps.clone_scale;
						const int cx = int(Math::floor(cq.x)), cz = int(Math::floor(cq.y));
						float best = 1e9f;
						uint32_t best_h = 0;
						for (int dz = -1; dz <= 1; dz++) {
							for (int dx = -1; dx <= 1; dx++) {
								const uint32_t h = hash_murmur3_one_32(uint32_t(cx + dx) * 73856093u ^ uint32_t(cz + dz) * 19349663u, uint32_t(ps.clone_scale * 16.0f) + 0x636c6eu);
								const Vector2 site(float(cx + dx) + 0.15f + 0.7f * float(h & 0xffff) / 65535.0f, float(cz + dz) + 0.15f + 0.7f * float(h >> 16) / 65535.0f);
								const float d2 = site.distance_squared_to(cq);
								if (d2 < best) {
									best = d2;
									best_h = h;
								}
							}
						}
						clone_variant = int(hash_murmur3_one_32(best_h, 0x766172u) % uint32_t(variants));
					}
					int variant = known_pt ? p_setup.known[ki].variant : fire_variant >= 0 ? fire_variant : (bank_variant >= 0 ? bank_variant : (clone_variant >= 0 ? clone_variant : MIN(int(r * variants), variants - 1)));
					if (hay_stalk) {
						variant += ps.base_variants;
					}
					// Stilt roots: raised by the variant's lift along its own up (scaled and tilted with it).
					const Vector3 lift = variant < int(ps.base_lifts.size()) ? b.xform(Vector3(0.0f, ps.base_lifts[variant], 0.0f)) : Vector3();
					const Transform3D world(b, Vector3(xz.x, y, xz.y) + lift);
					if (is_log && variant < int(ps.deadwood_axes.size()) && ps.deadwood_axes[variant].size() >= 7) {
						const PackedFloat32Array &ax = ps.deadwood_axes[variant];
						const Vector3 la = world.xform(Vector3(ax[0], ax[1], ax[2]));
						const Vector3 lb = world.xform(Vector3(ax[3], ax[4], ax[5]));
						// The reach profile (float 7 the count N, then N reaches evenly from a to b,
						// measured to the outside of the moss): one piece per span, so plants beside
						// and on the log follow its real width and bends instead of the widest reach.
						// Older 7-float meshes are one piece of that radius.
						// Newer meshes add the stem's centreline: N points (x, y, z, girth to the outside
						// of the moss) along it, so a bent stick or branch is its own thin wood, not a
						// fat straight piece over its chord (whose reach takes the bend).
						const int n = ax.size() >= 8 ? int(ax[7]) : 0;
						const bool profile = n >= 2 && ax.size() >= 8 + n;
						const bool centreline = profile && ax.size() >= 8 + 5 * n;
						const int pieces = profile ? n - 1 : 1;
						for (int k = 0; k < pieces; k++) {
							Deadwood log = { la, lb, ax[6] * scale };
							if (centreline) {
								const int c = 8 + n + 4 * k;
								log.a = world.xform(Vector3(ax[c], ax[c + 1], ax[c + 2]));
								log.b = world.xform(Vector3(ax[c + 4], ax[c + 5], ax[c + 6]));
								log.radius = MAX(0.5f * (ax[c + 3] + ax[c + 7]) * scale - DEADWOOD_MOSS_LIFT, 0.01f);
							} else if (profile) {
								log.a = la.lerp(lb, float(k) / float(pieces));
								log.b = la.lerp(lb, float(k + 1) / float(pieces));
								log.radius = MAX(0.5f * (ax[8 + k] + ax[9 + k]) * scale - DEADWOOD_MOSS_LIFT, 0.01f);
							}
							leave_wood(left, take, from, log);
							if (out) {
								out->deadwood.push_back(log);
							}
						}
						// Its cracks and bark edges (tree_deadwood_features), where wood feeders root.
						if (variant < int(ps.deadwood_features.size())) {
							const PackedFloat32Array &fa = ps.deadwood_features[variant];
							const Basis nb = world.basis.inverse().transposed();
							for (int f = 0; f + 7 < fa.size(); f += 8) {
								Deadwood d;
								d.feature = int8_t(fa[f]);
								d.a = world.xform(Vector3(fa[f + 1], fa[f + 2], fa[f + 3]));
								d.b = d.a + nb.xform(Vector3(fa[f + 4], fa[f + 5], fa[f + 6])).normalized() * 0.01f; // Kept short: the grid takes the a-b span.
								d.radius = 0.0f;
								leave_wood(left, take, from, d);
								if (out) {
									out->deadwood.push_back(d);
								}
							}
						}
						// An uprooted tree's pit (cx, cy, cz, radius, depth in mesh space): bare soil.
						if (variant < int(ps.deadwood_pits.size()) && ps.deadwood_pits[variant].size() >= 4) {
							const PackedFloat32Array &pit = ps.deadwood_pits[variant];
							Deadwood d;
							d.a = d.b = world.xform(Vector3(pit[0], pit[1], pit[2]));
							d.radius = pit[3] * scale;
							d.pit = true;
							leave_wood(left, take, from, d);
							if (out) {
								out->deadwood.push_back(d);
							}
						}
					}
					// The stone its roots grow over: a disc of its widest half extent, kept clear.
					if (variant < int(ps.root_stones.size()) && ps.root_stones[variant].size() >= 6) {
						const PackedFloat32Array &st = ps.root_stones[variant];
						Deadwood d;
						d.a = d.b = world.xform(Vector3(st[0], st[1], st[2]));
						d.radius = (MAX(st[3], st[5]) + ROOT_STONE_MARGIN) * scale;
						d.pit = true;
						d.stone = true;
						leave_wood(left, take, from, d);
						if (out) {
							out->deadwood.push_back(d);
						}
					}
					if (!out) {
						continue;
					}
					out->species[s].xforms[variant].push_back(p_setup.to_local * world);
					// Custom data for the plant shader: the rank among the plants kept here (blue noise,
					// so thinning by distance keeps the field even), the species' range, size, species.
					// y: the range in whole metres, and in its fraction the light the plant grew in
					// (VegetationLight), which tints its leaves; species without a range get neither.
					const float light = (1.0f - shade) * VegetationLight::exposure(map, p_setup.sun_mean, xz.x, xz.y);
					const float range_light = range > 0.0f ? MAX(Math::floor(range), 1.0f) + VegetationLight::pack(light) / 101.0f : 0.0f;
					// w: the species, and in its fraction the regrowth flush on burnt ground (the plant shader's fresh
					// green): full on a fresh burn, gone by a year and a half.
					const float burn_age = p_setup.burn.is_empty() ? -1.0f : p_setup.burn_at(xz);
					const float flush = burn_age < 0.0f ? 0.0f : 1.0f - Math::smoothstep(0.0f, 1.5f, burn_age);
					// x: the rank in its fraction and the far tail's end in whole metres (vegetation_far_scale()).
					const float tail = ps.reach > range ? Math::floor(ps.reach) : 0.0f;
					out->species[s].customs[variant].push_back(Color(tail + CLAMP(rank / MAX(keep, 1e-4f), 0.0f, 0.999f), range_light, scale, float(s) + flush * 0.99f));
					if (ps.far_color.a > 0.0f && range > 0.0f) {
						// The ground a plant hides: a disc of half its spacing, scaled.
						const float rr = 0.5f * sp->get_spacing() * scale;
						out->far.push_back({ xz, ps.far_color, float(ps.far_color.a * Math::PI * rr * rr), range });
					}
					out->species[s].positions.push_back(world.origin);
					if (ps.frontal > 0.0f) {
						out->shelter.push_back(Vector3(world.origin.x, world.origin.z, ps.frontal * scale * scale));
					}
					out->count++;
				}
				if (left) {
					_ground_store(r_run, s, tile, take ? -1 : tile_k, claimed, left);
				}
			}
		}
		r_run.free_own_tiles();
	}
	r_run.next_species = species_count;
	return true;
}

// A cell's MultiMesh: one record per plant, or for a rigged tree one per bone, which TreeWind3D
// (target: this field) poses each frame.
// Records 16 floats each (TRANSFORM_3D and custom data, multimesh_set_buffer()'s layout).
static constexpr int DRAW_BLOCK_STRIDE = 16;

// An unused slot: no extent, far outside every view's box and every record's visibility range (multimesh_cull.glsl
// drops it before any LOD or draw).
static void _draw_block_hidden_records(float *r_out, uint32_t p_count) {
	memset(r_out, 0, sizeof(float) * DRAW_BLOCK_STRIDE * p_count);
	for (uint32_t i = 0; i < p_count; i++) {
		float *d = r_out + i * DRAW_BLOCK_STRIDE;
		d[3] = 1.0e7f;
		d[7] = -1.0e7f;
		d[11] = 1.0e7f;
	}
}

static void _draw_block_member_records(const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs, float *r_out) {
	for (uint32_t i = 0; i < p_xforms.size(); i++) {
		const Transform3D &t = p_xforms[i];
		float *d = r_out + i * DRAW_BLOCK_STRIDE;
		d[0] = t.basis.rows[0][0];
		d[1] = t.basis.rows[0][1];
		d[2] = t.basis.rows[0][2];
		d[3] = t.origin.x;
		d[4] = t.basis.rows[1][0];
		d[5] = t.basis.rows[1][1];
		d[6] = t.basis.rows[1][2];
		d[7] = t.origin.y;
		d[8] = t.basis.rows[2][0];
		d[9] = t.basis.rows[2][1];
		d[10] = t.basis.rows[2][2];
		d[11] = t.origin.z;
		const Color &c = p_customs[i];
		d[12] = c.r;
		d[13] = c.g;
		d[14] = c.b;
		d[15] = c.a;
	}
}

// The plant shader moves vertices well past the rest pose (PlantGenerator::get_displacement_bound(): a press lays a part
// down, far cards grow, the far scale), with no wind too. Culling trusts a mesh's AABB, so each plant mesh drawn here
// declares a box that holds every pose (PlantGenerator::get_pose_aabb()) as its custom AABB (Godot's contract for vertex-moving shaders; Unreal's Max
// World Position Offset Displacement, by which Nanite grows its instance and cluster bounds): the CPU culler and the
// GPU-driven cull (which also grows each cluster's sphere by it) then never drop a plant whose leaves still show.
// Impostor quads lean as a whole (plant_impostor.cpp, at most 1.1 rad) and take the far scale. Meshes that already
// carry a custom AABB keep their producer's.
// The mesh's own shape, not the box _declare_vertex_bound() grew for its sway: the field's shape stats (crown top,
// spread, ground cover, far shell) read this, so they do not change with the declared bound.
AABB VegetationField3D::_rest_aabb(const Ref<Mesh> &p_mesh) {
	const Ref<ArrayMesh> plant = p_mesh;
	if (plant.is_valid() && plant->has_meta(SNAME("plant_shape_aabb")) && plant->get_parts().is_empty()) {
		return plant->get_meta(SNAME("plant_shape_aabb")); // Without the vertices that only its far levels use.
	}
	return p_mesh->has_meta(SNAME("vertex_rest_aabb")) ? AABB(p_mesh->get_meta(SNAME("vertex_rest_aabb"))) : p_mesh->get_aabb();
}

void VegetationField3D::_declare_vertex_bound(const Ref<Mesh> &p_mesh) {
	Ref<ArrayMesh> am = p_mesh;
	if (am.is_null() || am->get_surface_count() == 0) {
		return;
	}
	static Mutex mutex;
	static HashSet<ObjectID> told;
	bool first = false;
	{
		MutexLock lock(mutex);
		first = !told.has(am->get_instance_id());
		if (first) {
			told.insert(am->get_instance_id());
		}
	}
	if (first) {
		PlantGenerator::set_card_lod_distances(am); // A mesh from the world cache: its leaf levels' distances, parts too.
		// A shoot moves by its leaves' flutter alone, so the GPU tests each on its own (rendering/gpu_driven/part_culling).
		// Read once: a material made to flutter more after this outgrows its shoot's box.
		const TypedArray<MultiMesh> parts = am->get_parts();
		for (int i = 0; i < parts.size(); i++) {
			const Ref<MultiMesh> part = parts[i];
			const Ref<Mesh> shoot = part.is_valid() ? part->get_mesh() : Ref<Mesh>();
			const float displacement = TreeGenerator::get_shoot_displacement(shoot);
			if (displacement >= 0.0f) {
				RS::get_singleton()->mesh_set_motion_bounds(shoot->get_rid(), AABB(), 0.0f, displacement, Vector2());
			}
			// A bamboo's twig leans with its culm.
			const float card = PlantGenerator::get_part_lean(shoot);
			if (card >= 0.0f) {
				RS::get_singleton()->mesh_set_motion_bounds(shoot->get_rid(), AABB(), 0.0f, 0.0f, Vector2());
				RS::get_singleton()->mesh_set_part_lean(shoot->get_rid(), PlantGenerator::LEAN_MAX, card);
			}
		}
	}
	if (am->get_custom_aabb() != AABB()) {
		return;
	}
	static HashSet<ObjectID> declared;
	{
		MutexLock lock(mutex);
		if (declared.has(am->get_instance_id())) {
			return;
		}
		declared.insert(am->get_instance_id());
	}
	bool rigged = false;
#ifdef VEGETATION_HAS_TREE_WIND
	rigged = TreeWind3D::get_mesh_bone_count(am) > 0;
#endif
	const float flutter = rigged ? -1.0f : TreeGenerator::get_shoot_displacement(am);
	if (flutter >= 0.0f) {
		// A shrub or a tree without bones moves by its leaves' flutter alone: a box and clusters no larger than that.
		const AABB still = am->get_aabb();
		am->set_meta(SNAME("vertex_rest_aabb"), still);
		am->set_custom_aabb(still.grow(flutter));
		RS::get_singleton()->mesh_set_motion_bounds(am->get_rid(), AABB(), 0.0f, flutter, Vector2());
		return;
	}
	const Ref<ShaderMaterial> mat = am->surface_get_material(0);
	if (mat.is_null()) {
		return; // Crown hulls (StandardMaterial3D) do not move.
	}
	const AABB rest = am->get_aabb();
	float bound = 0.0f;
	if (am->has_meta(SNAME("impostor_of"))) {
		const float top = MAX(rest.get_end().y, 0.0f);
		const float reach = MAX(rest.position.abs().length(), rest.get_end().abs().length());
		const float lean = Math::sin(1.1f) * 0.5f * top;
		bound = lean + 0.6f * (reach + lean);
	} else {
		if (mat->get_shader().is_null() || !mat->get_shader()->get_code().contains("plant_pose(")) {
			return; // Not PlantGenerator's plant shader (trees sway by their own bones).
		}
		bound = PlantGenerator::get_displacement_bound(am);
	}
	if (bound <= 0.0f) {
		return;
	}
	// The root too: the shrinking effects (fire, the far fade, torn out) pull vertices towards it.
	am->set_meta(SNAME("vertex_rest_aabb"), rest);
	if (am->has_meta(SNAME("impostor_of"))) {
		am->set_custom_aabb(rest.merge(AABB(Vector3(), Vector3())).grow(bound));
		return;
	}
	am->set_custom_aabb(PlantGenerator::get_pose_aabb(am));
	am->set_meta(SNAME("vertex_displacement"), bound);
}

// The box of the poses near the camera (RenderingServer.mesh_set_motion_bounds()), before the far scale of the plants it
// is drawn with starts (vegetation_far_scale(), by a plant's custom data): the nearest start of the species that share it.
void VegetationField3D::_declare_near_poses(const Ref<Mesh> &p_mesh, const Color &p_custom) {
	if (p_mesh.is_null() || !p_mesh->has_meta(SNAME("vertex_displacement"))) {
		return;
	}
	const float range = Math::floor(p_custom.g);
	const float reach = Math::floor(p_custom.r);
	float distance = 40.0f; // Farther out a plant's box is a few pixels either way, and the small leaves have grown.
	if (range > 0.0f) {
		distance = MIN(distance, range * (reach > range ? 0.5f : 0.35f));
	}
	static Mutex mutex;
	static HashMap<ObjectID, float> declared;
	{
		MutexLock lock(mutex);
		const float *before = declared.getptr(p_mesh->get_instance_id());
		if (before && *before <= distance) {
			return;
		}
	}
	const AABB near_aabb = PlantGenerator::get_pose_aabb(p_mesh, distance);
	MutexLock lock(mutex);
	const float *before = declared.getptr(p_mesh->get_instance_id());
	if (before && *before <= distance) {
		return; // Another thread's was nearer meanwhile.
	}
	declared[p_mesh->get_instance_id()] = distance;
	RS::get_singleton()->mesh_set_motion_bounds(p_mesh->get_rid(), near_aabb, distance, p_mesh->get_meta(SNAME("vertex_displacement")), Vector2(PlantGenerator::GROUND_LIFT, PlantGenerator::GROUND_SINK));
}

// Some records' box, in their node's space (upright, in metres), down to where the ground they stand on can sink and up to
// where it can heave (PlantGenerator::GROUND_SINK), as the GPU tests each record (mesh_set_motion_bounds()).
static AABB _records_aabb(const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_xforms) {
	const AABB mesh_aabb = p_mesh->get_aabb();
	AABB box;
	for (uint32_t i = 0; i < p_xforms.size(); i++) {
		const AABB b = p_xforms[i].xform(mesh_aabb);
		box = i == 0 ? b : box.merge(b);
	}
	if (!p_xforms.is_empty() && p_mesh->has_meta(SNAME("vertex_displacement"))) {
		box.position.y -= PlantGenerator::GROUND_SINK;
		box.size.y += PlantGenerator::GROUND_SINK + PlantGenerator::GROUND_LIFT;
	}
	return box;
}

VegetationField3D::CellRecords &VegetationField3D::_keep_cell_records(const Ref<MultiMesh> &p_mm) const {
	if (cell_records.size() >= cell_records_sweep) {
		LocalVector<ObjectID> gone;
		for (const KeyValue<ObjectID, CellRecords> &kv : cell_records) {
			if (!ObjectDB::get_instance(kv.key)) {
				gone.push_back(kv.key);
			}
		}
		for (const ObjectID &id : gone) {
			cell_records.erase(id);
		}
		cell_records_sweep = MAX(256u, cell_records.size() * 2);
	}
	CellRecords &records = cell_records[p_mm->get_instance_id()];
	records.version = p_mm->get_records_version();
	return records;
}

// A cell's plants, one a plant (a tree with bones draws one record a bone).
const VegetationField3D::CellRecords &VegetationField3D::_cell_records(const Ref<MultiMesh> &p_mm) const {
	const int bones = MAX(p_mm->get_bones_per_instance(), 1);
	const uint32_t count = p_mm->get_instance_count() / bones;
	const CellRecords *known = cell_records.getptr(p_mm->get_instance_id());
	if (!known || known->version != p_mm->get_records_version() || known->xforms.size() != count) {
		// Filled before its mesh was asked for the first time, or changed since: read back once.
		asked_meshes.insert(p_mm->get_mesh()->get_instance_id());
		CellRecords &records = _keep_cell_records(p_mm);
		records.xforms.resize(count);
		records.customs.resize(p_mm->is_using_custom_data() ? count : 0);
		for (uint32_t i = 0; i < count; i++) {
			records.xforms[i] = p_mm->get_instance_transform(i * bones);
			if (!records.customs.is_empty()) {
				records.customs[i] = p_mm->get_instance_custom_data(i * bones);
			}
		}
		known = &records;
	}
	return *known;
}

// Where a cell draws its plants: trees that TreeWind3D moves stand where it last put them (felled ones collapsed).
const LocalVector<Transform3D> &VegetationField3D::_cell_transforms(const Ref<MultiMesh> &p_mm, LocalVector<Transform3D> &r_swaying) const {
#ifdef VEGETATION_HAS_TREE_WIND
	if (p_mm->get_bones_per_instance() > 1 && TreeWind3D::get_drawn_trees(p_mm, r_swaying)) {
		return r_swaying;
	}
#endif
	return _cell_records(p_mm).xforms;
}

void VegetationField3D::_fill_cell(const Ref<MultiMesh> &p_mm, const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs) {
	_write_cell(p_mm, p_mesh, p_xforms, p_customs);
	if (asked_meshes.has(p_mesh->get_instance_id())) {
		CellRecords &records = _keep_cell_records(p_mm);
		records.xforms = p_xforms;
		records.customs = p_customs;
	}
}

void VegetationField3D::_write_cell(const Ref<MultiMesh> &p_mm, const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs) {
#ifdef VEGETATION_HAS_TREE_WIND
	if (TreeWind3D::get_mesh_bone_count(p_mesh) > 0) {
		TreeWind3D::fill_rest(p_mm, p_mesh, p_xforms, p_customs);
		return;
	}
#endif
	_declare_vertex_bound(p_mesh);
	if (!p_customs.is_empty()) {
		_declare_near_poses(p_mesh, p_customs[0]);
	}
	p_mm->set_instance_count(p_xforms.size());
	if (p_xforms.is_empty()) {
		return; // A draw block starts empty; there is no buffer to set.
	}
	// All records in one call: set one by one, each went through the server's queue and marked its region changed, and the
	// records' copy grew twice.
	Vector<float> records;
	records.resize(p_xforms.size() * DRAW_BLOCK_STRIDE);
	float *w = records.ptrw();
	for (uint32_t i = 0; i < p_xforms.size(); i++, w += DRAW_BLOCK_STRIDE) {
		const Transform3D &x = p_xforms[i];
		for (int row = 0; row < 3; row++) {
			w[row * 4 + 0] = x.basis.rows[row][0];
			w[row * 4 + 1] = x.basis.rows[row][1];
			w[row * 4 + 2] = x.basis.rows[row][2];
			w[row * 4 + 3] = x.origin[row];
		}
		const Color &c = p_customs[i];
		w[12] = c.r;
		w[13] = c.g;
		w[14] = c.b;
		w[15] = c.a;
	}
	RS::get_singleton()->multimesh_set_buffer(p_mm->get_rid(), records);
	if (p_mesh->has_meta(SNAME("vertex_displacement"))) {
		p_mm->set_custom_aabb(_records_aabb(p_mesh, p_xforms));
	}
}

// Near meshes on demand. Within 1.2 x near_range a far cell asks its source for the near mesh
// every frame until it has it, then gets its near cell with the same crossfade as eager near
// meshes; beyond 1.5 x the near cell is freed (and the source may free the mesh).
// A cell's lod_record_scale: its biggest plant's scale. The renderer picks a MultiMesh's mesh LOD by the node's own scale
// only, not the instances' (a plant scaled 2.2 took the LOD of one at 1, coarser than its size on screen needs);
// by the biggest, no plant in the cell gets a coarser one than its size calls for (as the rock cells do).
// A mesh's full-detail triangle count (its surfaces' indices, or vertices where not indexed).
int64_t VegetationField3D::_mesh_triangles(const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null()) {
		return 0;
	}
	int64_t n = 0;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		const int idx = p_mesh->surface_get_array_index_len(i);
		n += (idx > 0 ? idx : p_mesh->surface_get_array_len(i)) / 3;
	}
	// Instanced parts (ArrayMesh.parts, a tree's shoots) draw their mesh at every record.
	const Ref<ArrayMesh> am = p_mesh;
	if (am.is_valid()) {
		const TypedArray<MultiMesh> parts = am->get_parts();
		for (int k = 0; k < parts.size(); k++) {
			const Ref<MultiMesh> mm = parts[k];
			if (mm.is_valid() && mm->get_mesh().is_valid() && mm->get_mesh() != p_mesh) {
				n += _mesh_triangles(mm->get_mesh()) * int64_t(mm->get_instance_count());
			}
		}
	}
	return n;
}

// The cell size a heavy species' tile is cut into (0: not heavy). A cell picks its LOD by its nearest point, so a cell
// of size c seen from d away gives its far trees up to (d + c * 1.41) / d of their own distance: cells of about half
// the tile's distance keep that within about 1.7, from HEAVY_CELL at the camera's own tile to the whole tile from two
// tiles off. Powers of two, so a tile is cut again only when its distance band changes (each cell is a draw and a
// MultiMesh: cutting every tile in range finely cost about 1 GB on the showcase meadow, trees 30 Nov).
float VegetationField3D::_heavy_cell(const PlaceSpecies &p_species, const Vector2i &p_tile, float p_tile_size) const {
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	if (p_species.heavy_frame == UINT64_MAX || frame - p_species.heavy_frame >= HEAVY_COUNT_FRAMES) {
		p_species.heavy_frame = frame;
		p_species.heavy = !p_species.meshes.is_empty() && _mesh_triangles(p_species.meshes[0]) > HEAVY_TRIANGLES;
	}
	if (!p_species.heavy) {
		return 0.0f;
	}
	float d = 0.0f;
	if (stream_eye_valid) {
		const Vector2 lo = Vector2(p_tile) * p_tile_size;
		const Vector2 e(stream_eye.x, stream_eye.z);
		d = Vector2(MAX(MAX(lo.x - e.x, e.x - (lo.x + p_tile_size)), 0.0f), MAX(MAX(lo.y - e.y, e.y - (lo.y + p_tile_size)), 0.0f)).length();
	}
	float c = HEAVY_CELL;
	while (c * 2.0f <= d * 0.5f && c < p_tile_size) {
		c *= 2.0f;
	}
	return MIN(c, p_tile_size);
}

real_t VegetationField3D::_lod_scale(const LocalVector<Transform3D> &p_xforms) {
	real_t s = 0.0;
	for (const Transform3D &x : p_xforms) {
		const Vector3 k = x.basis.get_scale_abs();
		s = MAX(s, MAX(k.x, MAX(k.y, k.z)));
	}
	return MAX(s, real_t(0.001));
}

void VegetationField3D::_lazy_near_update(const Vector3 &p_camera) {
	// Ice storms (trees.md 5be): the glaze over each near cell (WorldWeather.glaze_at, read twice a second), in bands; a
	// near mesh grows its band's ice as geometry, and a cell whose band changes gets a new near cell once it is built
	// (the old one draws meanwhile). The local season likewise (trees.md 5bi): WorldWeather.season_at over the cell,
	// banded by the source (TreeGenerator.near_season_band), so a late-frost hollow or a slope not yet in leaf grows
	// its own leaf state in the near mesh.
	WorldContracts *wc = WorldContracts::get_singleton();
	const Ref<WorldWeather> weather = wc ? wc->get_weather() : Ref<WorldWeather>();
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	const bool glaze_check = weather.is_valid() && now - glaze_checked_usec > 500000;
	if (glaze_check) {
		glaze_checked_usec = now;
	}
	auto near_code = [](int p_variant, int p_glaze, int p_season) {
		return p_variant + TreeGenerator::NEAR_GLAZE_STRIDE * p_glaze + TreeGenerator::NEAR_SEASON_STRIDE * p_season;
	};
	auto make_near = [&](LazyNear &c, const Ref<Mesh> &p_mesh) {
		if (c.in_block) {
			const Vector4i &k = c.far_ref.key;
			const int form = ~(DRAW_PASS_MASK << 22);
			_draw_block_remove(c.far_ref);
			c.far_ref = _draw_block_add(Vector4i((k.x & form) | (DRAW_PASS_FAR_SWAPPED << 22), k.y, k.z, 0), c.far_mesh, c.xforms, c.customs);
			c.near_ref = _draw_block_add(Vector4i((k.x & form) | (DRAW_PASS_NEAR << 22), k.y, k.z, near_code(c.variant, c.glaze_band, c.season_band) + 1), p_mesh, c.xforms, c.customs);
			c.near_drawn = true;
			return;
		}
		Ref<MultiMesh> mm;
		mm.instantiate();
		mm->set_transform_format(MultiMesh::TRANSFORM_3D);
		mm->set_use_custom_data(true);
		mm->set_mesh(p_mesh);
		_fill_cell(mm, p_mesh, c.xforms, c.customs);
		const float margin = impostors_traced ? 0.0f : MAX(c.range * 0.1f, 1.0f);
		c.near = memnew(MultiMeshInstance3D);
		c.near->set_lod_record_scale(_lod_scale(c.xforms));
		c.near->set_name(String(c.far->get_name()) + "_Near");
		c.near->set_multimesh(mm);
		c.near->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
		c.near->set_visibility_range_end(c.range);
		c.near->set_visibility_range_end_margin(margin);
		_add_cell(c.near);
		// Instanced shoots (trees.md 9j): the near mesh's parts (ArrayMesh.parts) hang under each tree's record of the
		// near MultiMesh (RenderingServer.mesh_set_parts), with its range and crossfade.
		c.far->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
		c.far->set_visibility_range_begin(c.range);
		c.far->set_visibility_range_begin_margin(margin);
	};
	near_waiting = 0;
	for (KeyValue<uint64_t, LazyNear> &kv : lazy_near) {
		LazyNear &c = kv.value;
		const float d = c.centre.distance_to(p_camera);
		int glaze = c.glaze_band;
		int season = c.season_band;
		if (weather.is_null()) {
			glaze = 0;
			season = 0;
		} else if (glaze_check && d <= c.range * 1.2f) {
			glaze = TreeGenerator::glaze_band(weather->glaze_at(c.centre));
			const TreeGenerator *tg = Object::cast_to<TreeGenerator>(ObjectDB::get_instance(c.source));
			season = tg ? tg->near_season_band(weather->season_at(c.centre)) : 0;
		}
		const int want = near_code(c.variant, glaze, season);
		if (c.near || c.near_drawn) {
			if (d > c.range * 1.5f) {
				_lazy_near_free(c);
				continue;
			}
			if (want != near_code(c.variant, c.glaze_band, c.season_band)) {
				Object *src = ObjectDB::get_instance(c.source);
				const Ref<Mesh> mesh = src ? Ref<Mesh>(src->call(SNAME("request_near_mesh"), c.key, want)) : Ref<Mesh>();
				if (mesh.is_valid()) {
					_lazy_near_free(c);
					c.glaze_band = glaze;
					c.season_band = season;
					make_near(c, mesh);
				}
			}
			continue;
		}
		c.glaze_band = glaze;
		c.season_band = season;
		if (d > c.range * 1.2f) {
			continue;
		}
		Object *src = ObjectDB::get_instance(c.source);
		if (!src) {
			continue;
		}
		const Ref<Mesh> mesh = src->call(SNAME("request_near_mesh"), c.key, want);
		if (mesh.is_null()) {
			near_waiting++;
			continue; // Still building.
		}
		make_near(c, mesh);
	}
	_draw_blocks_flush(); // The forms that changed, in the frame they do.
}

void VegetationField3D::_lazy_near_free(LazyNear &p_cell) {
	if (p_cell.in_block) {
		if (p_cell.near_drawn) {
			_draw_block_remove(p_cell.near_ref);
			_draw_block_remove(p_cell.far_ref);
			const Vector4i &k = p_cell.far_ref.key;
			p_cell.far_ref = _draw_block_add(Vector4i((k.x & ~(DRAW_PASS_MASK << 22)) | (DRAW_PASS_FAR << 22), k.y, k.z, 0), p_cell.far_mesh, p_cell.xforms, p_cell.customs);
			p_cell.near_drawn = false;
		}
		return;
	}
	if (!p_cell.near) {
		return;
	}
	if (p_cell.near->get_parent()) {
		p_cell.near->get_parent()->remove_child(p_cell.near);
	}
	memdelete(p_cell.near);
	p_cell.near = nullptr;
	if (p_cell.far) {
		p_cell.far->set_visibility_range_begin(0.0f);
		p_cell.far->set_visibility_range_begin_margin(0.0f);
	}
}

void VegetationField3D::_lazy_near_drop(MultiMeshInstance3D *p_far) {
	LazyNear *c = lazy_near.getptr(p_far->get_instance_id());
	if (!c) {
		return;
	}
	c->far = nullptr;
	_lazy_near_free(*c);
	lazy_near.erase(p_far->get_instance_id());
}

// Adds a placed tile's plants to the scene: one MultiMeshInstance3D per species mesh variant,
// split into cells where the species swaps meshes by distance. Main thread.
// The share of a species' plants (by rank) kept p_distance metres from the camera: the plant shader's
// vegetation_far_scale() without its 1.12 overlap. Past half the range with the square of the distance when the
// species has a far tail (p_reach > p_range), fading out over the tail's last quarter; else from 1 at 35% of the
// range to 0 at the range.
float VegetationField3D::_far_keep(float p_range, float p_reach, float p_distance) {
	if (p_range <= 0.0f) {
		return 1.0f;
	}
	if (p_reach <= p_range) {
		return CLAMP((p_range - p_distance) / (p_range * 0.65f), 0.0f, 1.0f);
	}
	const float d0 = 0.5f * p_range;
	const float tail = d0 * d0 / MAX(p_distance * p_distance, d0 * d0);
	return tail * CLAMP((p_reach - p_distance) / (p_reach * 0.25f), 0.0f, 1.0f);
}

// A surface with leaf cards ranked for the plant shader's card reduction (PlantGenerator._card_lods(): CUSTOM0 as four
// floats, pivot and length + rank).
static bool _mesh_has_cards(const Ref<Mesh> &p_mesh) {
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		const uint64_t format = p_mesh->surface_get_format(s);
		if ((format & Mesh::ARRAY_FORMAT_CUSTOM0) && ((format >> Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) & Mesh::ARRAY_FORMAT_CUSTOM_MASK) == Mesh::ARRAY_CUSTOM_RGBA_FLOAT) {
			return true;
		}
	}
	return false;
}

MultiMeshInstance3D *VegetationField3D::_cell_node(const PlaceSetup &p_setup, int p_species, int p_variant, int p_pass, const Ref<Mesh> &p_draw_mesh, bool p_near_swap, bool p_hull, float p_span, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs, const String &p_name) {
	const PlaceSpecies &ps = p_setup.species[p_species];
	const float range = ps.range;
	const float reach = MAX(ps.reach, range);
	const float near_range = ps.sp->get_near_range();
	const bool near_pass = p_pass == DRAW_PASS_NEAR;
	const bool hull_pass = p_pass == DRAW_PASS_HULL;
	Ref<MultiMesh> mm;
	mm.instantiate();
	mm->set_transform_format(MultiMesh::TRANSFORM_3D);
	mm->set_use_custom_data(true);
	mm->set_mesh(p_draw_mesh);
	_fill_cell(mm, p_draw_mesh, p_xforms, p_customs);
	if (ps.sp->get_detail_size() > 0.0f) {
		// Small items (PlantSpecies.detail_size): the path tracer instances their shared shapes (vegetation_detail.h).
		VegetationDetail::trace_instanced(mm);
	}
	if ((range > 0.0f || _mesh_has_cards(p_draw_mesh)) && !(near_pass && ps.near_meshes.is_empty())) {
		// The plant shader shrinks leaf cards out by rank and grows the survivors to keep the covered area, and past
		// 35% of the range thins whole plants and grows the rest (plant_pose()); the mesh's own LODs drop only what it
		// has already shrunk. A cluster LOD hierarchy (Forward+ GPU-driven step 5c) simplifies the rest shape by
		// edge collapse, which takes area out of the cards the shader keeps and grows: blocks of such plants (more
		// than 64, so GPU-culled by clusters) drew a sparser, brighter sward than cells at the same distance. Nanite
		// meets the same loss with Preserve Area (it dilates the open edges of what survives); these meshes already
		// keep their area through their own LODs, so they keep those.
		RS::get_singleton()->mesh_set_cluster_lod(p_draw_mesh->get_rid(), false);
		// Streamed pages are the exception: their foliage hierarchy dilates open borders and bounds each group's error
		// by the area its simplification loses (docs/ideas/cluster-blas-main.md, "Leaves"). Built only with geometry
		// streaming on. Leaf cards stay out of that simplification while the shader reduces them: the pages drop each
		// group of cards only once the shader has shrunk every card in it to nothing, and the shader grows the survivors
		// on pages too, so both paths draw the same leaves ("Leaf cards in the pages").
		PlantGenerator::set_cluster_foliage(p_draw_mesh);
	}
	MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
	mmi->set_lod_record_scale(_lod_scale(p_xforms));
	mmi->set_name(p_name);
	mmi->set_multimesh(mm);
	if (p_near_swap && !hull_pass) {
		// Crossfade: both draw over the margin, each dithered in or out
		// (GeometryInstance3D fade mode Self), so the swap never pops.
		// No margin under path tracing: the TLAS takes both cells inside it (no dither
		// there), so plants in the band would be traced twice (_set_swap_margins()).
		const float margin = impostors_traced ? 0.0f : MAX(near_range * 0.1f, 1.0f);
		has_near_swap = true;
		mmi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
		if (near_pass) {
			mmi->set_visibility_range_end(near_range);
			mmi->set_visibility_range_end_margin(margin);
		} else {
			mmi->set_visibility_range_begin(near_range);
			mmi->set_visibility_range_begin_margin(margin);
		}
	}
	if (range > 0.0f && !near_pass) {
		// Ground cover too small to see far away. The plant shader thins the instances
		// by rank and shrinks them out before the range (docs/ideas/plant-generator.md,
		// "Far distance"), so the tile is cut only once every plant in it is gone.
		// Godot measures to the cell's centre: a plant can be up to its half diagonal nearer.
		mmi->set_visibility_range_end(reach * 1.05f + 0.75f * p_span);
	}
	if (p_hull && !near_pass) {
		// The tree to far_hull_range, its hull past it (dithered over the margin; none under path tracing,
		// where the TLAS would take both).
		const float hull_margin = impostors_traced ? 0.0f : ps.far_hull_range * 0.05f;
		mmi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
		if (hull_pass) {
			mmi->set_visibility_range_begin(ps.far_hull_range);
			mmi->set_visibility_range_begin_margin(hull_margin);
		} else if (mmi->get_visibility_range_end() <= 0.0f || ps.far_hull_range < mmi->get_visibility_range_end()) {
			// Never later than the tile's own reach (a hull range past it would draw the trees further).
			mmi->set_visibility_range_end(ps.far_hull_range);
			mmi->set_visibility_range_end_margin(hull_margin);
		}
	}
	return mmi;
}

bool VegetationField3D::_draw_blocks_wanted() const {
	// Only where the renderer takes ranges, LOD and culling per record (RenderForwardClustered, steps 2, 3b and 4, and
	// RenderForwardMobile under its own switch, docs/ideas/mobile-multimesh-culling.md; Compatibility never does);
	// a view that traces rays, path traced or raster under ray traced GI, keeps the tiles' cells (its structures are
	// sized by them, and a block's near and far form and its unused slots would all be traced: rays know no range per
	// record). Required, not an optimisation: a
	// block's node range ends at its centre + 0.75 x its span (_cell_node()), so only the per-record range test
	// (multimesh_cull.glsl, step 4) ends each plant at its own reach, as its tile's cell did. A MultiMesh under 64
	// records is not tested per record: the plant shader still shrinks each plant out by its own distance before
	// reach, so its node end (centre + 0.75 x span) only has to lie past every plant's reach, which it does.
	const String rendering_method = OS::get_singleton()->get_current_rendering_method();
	bool culls_records = false;
	if (rendering_method == "forward_plus") {
		culls_records = GLOBAL_GET("rendering/gpu_driven/multimesh_culling");
	} else if (rendering_method == "mobile") {
		culls_records = GLOBAL_GET("rendering/gpu_driven/multimesh_culling_mobile");
	}
	return draw_block_size > 0.0f && !impostors_traced && !_rays_traced() && culls_records && bool(GLOBAL_GET("rendering/gpu_driven/multimesh_visibility_range")) && bool(GLOBAL_GET("rendering/gpu_driven/multimesh_lod"));
}

VegetationField3D::BlockRef VegetationField3D::_draw_block_add(const Vector4i &p_key, const Ref<Mesh> &p_draw_mesh, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs) {
	DrawBlock *blk = draw_blocks.getptr(p_key);
	if (!blk) {
		blk = &draw_blocks.insert(p_key, DrawBlock())->value;
	}
	blk->draw_mesh = p_draw_mesh;
	BlockRef ref;
	ref.key = p_key;
	ref.member = ++draw_block_serial;
	DrawBlock::Member &m = blk->members.insert(ref.member, DrawBlock::Member())->value;
	m.xforms = p_xforms;
	m.customs = p_customs;
	if (!blk->dirty) {
		blk->dirty = true;
		draw_blocks_dirty.push_back(p_key);
	}
	return ref;
}

void VegetationField3D::_draw_block_remove(const BlockRef &p_ref) {
	DrawBlock *blk = draw_blocks.getptr(p_ref.key);
	if (!blk) {
		return;
	}
	const DrawBlock::Member *m = blk->members.getptr(p_ref.member);
	if (m) {
		// Hidden and freed at the flush, in the frame the tile's new records are placed: never a hole between.
		if (m->slot != UINT32_MAX) {
			blk->released.push_back(Vector2i(m->slot, m->cap));
		}
		if (m->overflow) {
			blk->released_nodes.push_back(m->overflow);
		}
	}
	blk->members.erase(p_ref.member);
	if (!blk->dirty) {
		blk->dirty = true;
		draw_blocks_dirty.push_back(p_ref.key);
	}
}

void VegetationField3D::_draw_blocks_release(LocalVector<BlockRef> &r_refs) {
	for (const BlockRef &r : r_refs) {
		if (r.lazy == 0) {
			_draw_block_remove(r);
			continue;
		}
		const LazyNear *c = lazy_near.getptr(r.lazy);
		if (c) {
			_draw_block_remove(c->far_ref);
			if (c->near_drawn) {
				_draw_block_remove(c->near_ref);
			}
			lazy_near.erase(r.lazy);
		}
	}
	r_refs.clear();
}

// Trees in draw blocks (docs/ideas/tree-draw-blocks.md): the species whose cells were cut small for the renderer to
// swap a near mesh, end at a crown hull or pick a level of detail a few trees at a time. In a block it does all three
// per tree. Rigged meshes (TreeWind3D's bones) keep their cells: each is posed as a MultiMesh of its own.
bool VegetationField3D::_tree_blocks(const PlaceSpecies &p_species, const Ref<Mesh> &p_mesh) const {
#ifdef VEGETATION_HAS_TREE_WIND
	if (TreeWind3D::get_mesh_bone_count(p_mesh) > 0) {
		return false;
	}
#endif
	const bool near_swap = p_species.sp->get_near_range() > 0.0f && (p_species.near_meshes.size() > 0 || p_species.sp->get_near_mesh_source() != nullptr);
	return near_swap || (p_species.far_hull_range > 0.0f && p_mesh->has_meta(SNAME("tree_far_hull"))) || _mesh_triangles(p_species.meshes[0]) > HEAVY_TRIANGLES;
}

// A cell p_span across of trees with a crown hull draws it past far_hull_range, unless its own reach ends before the
// swap (the hull cells would begin past their end and never draw: 700 such cells in a valley of 18 m willows, hulls
// from 1446 m in tiles ending at 709 m).
bool VegetationField3D::_hull_drawn(const PlaceSpecies &p_species, const Ref<Mesh> &p_mesh, float p_span) const {
	return p_species.far_hull_range > 0.0f && p_mesh->has_meta(SNAME("tree_far_hull")) && (p_species.range <= 0.0f || p_species.far_hull_range < MAX(p_species.reach, p_species.range) * 1.05f + 0.75f * p_span);
}

// A block's node, or a member's own while it waits for its block: the ranges are its records' (their tile's cell's).
MultiMeshInstance3D *VegetationField3D::_draw_block_node(const PlaceSetup &p_setup, const Vector4i &p_key, const Ref<Mesh> &p_draw_mesh, float p_span, const LocalVector<Transform3D> &p_xforms, const LocalVector<Color> &p_customs, const String &p_suffix) {
	const int s = p_key.x & 0xFFF;
	const int v = (p_key.x >> 12) & 0x3FF;
	const int pass = (p_key.x >> 22) & DRAW_PASS_MASK;
	const PlaceSpecies &ps = p_setup.species[s];
	const Ref<Mesh> &mesh = ps.meshes[v % ps.meshes.size()];
	const bool tree = _tree_blocks(ps, mesh);
	const bool swap = pass == DRAW_PASS_NEAR || pass == DRAW_PASS_FAR_SWAPPED || (tree && ps.sp->get_near_range() > 0.0f && ps.near_meshes.size() > 0);
	const bool hull = tree && _hull_drawn(ps, mesh, p_setup.tile_size);
	const String name = vformat("%s_%d_%d_%s%d_%d", pass == DRAW_PASS_NEAR ? "PlantsNear" : (pass == DRAW_PASS_HULL ? "PlantsHull" : "Plants"), s, v, p_suffix, p_key.y, p_key.z);
	MultiMeshInstance3D *mmi = _cell_node(p_setup, s, v, pass, p_draw_mesh, swap, hull, p_span, p_xforms, p_customs, name);
	if (tree) {
		// Trees keep their own levels of detail (thinned leaves grown to hold their area), as their cells do: a cluster
		// hierarchy built by edge collapse takes area out of the crowns.
		RS::get_singleton()->mesh_set_cluster_lod(p_draw_mesh->get_rid(), false);
		if (ps.range > 0.0f && pass != DRAW_PASS_NEAR && (pass == DRAW_PASS_HULL || !hull)) {
			// Tree materials do not shrink a plant away at its reach: each tree ends at its tile's reach, dithered out,
			// not at the block's.
			const float end = MAX(ps.reach, ps.range) * 1.05f + 0.75f * p_setup.tile_size;
			const float margin = impostors_traced ? 0.0f : end * 0.05f;
			mmi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
			mmi->set_visibility_range_end(end - margin);
			mmi->set_visibility_range_end_margin(margin);
		}
	}
	return mmi;
}

// Room a member's range keeps past its records: a tile commits again with more of its tail's plants as the camera
// nears (_stream_update(): from 1.3 x its kept rank), so its next commit usually fits its own range.
static uint32_t _draw_block_member_cap(uint32_t p_records) {
	return p_records + p_records / 2 + 4;
}

void VegetationField3D::_draw_block_prepare(const DrawBlock &p_blk, DrawBlock::Member &r_member) {
	if (r_member.packed.size() == int(r_member.xforms.size() * DRAW_BLOCK_STRIDE)) {
		return;
	}
	r_member.packed.resize(r_member.xforms.size() * DRAW_BLOCK_STRIDE);
	_draw_block_member_records(r_member.xforms, r_member.customs, r_member.packed.ptrw());
	_declare_vertex_bound(p_blk.draw_mesh);
	if (!r_member.customs.is_empty()) {
		_declare_near_poses(p_blk.draw_mesh, r_member.customs[0]);
	}
	r_member.box = _records_aabb(p_blk.draw_mesh, r_member.xforms);
	r_member.bias = _lod_scale(r_member.xforms);
}

bool VegetationField3D::_draw_block_records(const MultiMeshInstance3D *p_node, LocalVector<Transform3D> &r_xforms, LocalVector<Color> &r_customs) const {
	if (!p_node->has_meta(SNAME("draw_block"))) {
		return false;
	}
	r_xforms.clear();
	r_customs.clear();
	const Vector4i key = p_node->get_meta(SNAME("draw_block"));
	const DrawBlock *blk = draw_blocks.getptr(key);
	if (!blk) {
		return true;
	}
	for (const KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
		if (kv.value.slot == UINT32_MAX) {
			continue; // In its own cell meanwhile (read there).
		}
		for (uint32_t i = 0; i < kv.value.xforms.size(); i++) {
			r_xforms.push_back(kv.value.xforms[i]);
			r_customs.push_back(kv.value.customs[i]);
		}
	}
	return true;
}

void VegetationField3D::_draw_block_free_nodes(DrawBlock &r_blk) {
	for (MultiMeshInstance3D *mmi : r_blk.nodes) {
		_draw_block_node_free(mmi);
	}
	r_blk.nodes.clear();
	for (KeyValue<uint32_t, DrawBlock::Member> &kv : r_blk.members) {
		if (kv.value.overflow) {
			_draw_block_node_free(kv.value.overflow);
			kv.value.overflow = nullptr;
		}
		kv.value.slot = UINT32_MAX;
		kv.value.cap = 0;
	}
	for (MultiMeshInstance3D *mmi : r_blk.released_nodes) {
		_draw_block_node_free(mmi);
	}
	r_blk.released_nodes.clear();
	r_blk.released.clear();
	r_blk.free_ranges.clear();
	r_blk.mm.unref();
	r_blk.capacity = 0;
}

void VegetationField3D::_draw_block_hide(DrawBlock &r_blk, const Vector2i &p_range) {
	if (p_range.y <= 0) {
		return;
	}
	Vector<float> hidden;
	hidden.resize(p_range.y * DRAW_BLOCK_STRIDE);
	_draw_block_hidden_records(hidden.ptrw(), p_range.y);
	RS::get_singleton()->multimesh_set_buffer_range(r_blk.mm->get_rid(), p_range.x, hidden);
	// Back into the free list, kept sorted and merged with its neighbours.
	uint32_t at = 0;
	while (at < r_blk.free_ranges.size() && r_blk.free_ranges[at].x < p_range.x) {
		at++;
	}
	r_blk.free_ranges.insert(at, p_range);
	if (at + 1 < r_blk.free_ranges.size() && r_blk.free_ranges[at].x + r_blk.free_ranges[at].y == r_blk.free_ranges[at + 1].x) {
		r_blk.free_ranges[at].y += r_blk.free_ranges[at + 1].y;
		r_blk.free_ranges.remove_at(at + 1);
	}
	if (at > 0 && r_blk.free_ranges[at - 1].x + r_blk.free_ranges[at - 1].y == r_blk.free_ranges[at].x) {
		r_blk.free_ranges[at - 1].y += r_blk.free_ranges[at].y;
		r_blk.free_ranges.remove_at(at);
	}
}

bool VegetationField3D::_draw_block_place(DrawBlock &r_blk, DrawBlock::Member &r_member) {
	const uint32_t n = r_member.xforms.size();
	const uint32_t want = _draw_block_member_cap(n);
	// First fit, with its room to grow where the range has it, else just its records.
	int fit = -1;
	for (uint32_t i = 0; i < r_blk.free_ranges.size(); i++) {
		if (uint32_t(r_blk.free_ranges[i].y) >= want) {
			fit = i;
			break;
		}
		if (fit < 0 && uint32_t(r_blk.free_ranges[i].y) >= n) {
			fit = i;
		}
	}
	if (fit < 0) {
		return false;
	}
	Vector2i &range = r_blk.free_ranges[fit];
	const uint32_t cap = MIN(want, uint32_t(range.y));
	r_member.slot = range.x;
	r_member.cap = cap;
	range.x += cap;
	range.y -= cap;
	if (range.y == 0) {
		r_blk.free_ranges.remove_at(fit);
	}
	// Its records only: the rest of its range is hidden already (free ranges are: spare as built, freed as hidden).
	if (n > 0) {
		_draw_block_prepare(r_blk, r_member);
		RS::get_singleton()->multimesh_set_buffer_range(r_blk.mm->get_rid(), r_member.slot, r_member.packed);
		if (!r_blk.aabb.encloses(r_member.box)) {
			r_blk.aabb = r_blk.aabb.merge(r_member.box);
			r_blk.mm->set_custom_aabb(r_blk.aabb);
		}
		if (r_member.bias > r_blk.lod_bias && !r_blk.nodes.is_empty()) {
			r_blk.lod_bias = r_member.bias;
			r_blk.nodes[0]->set_lod_record_scale(r_member.bias);
			if (!Engine::get_singleton()->is_editor_hint()) { // No wind bounds there, and no step to empty the list.
				motion_bound_cells.push_back(r_blk.nodes[0]->get_instance_id());
			}
		}
	}
	return true;
}

void VegetationField3D::_draw_block_build_slotted(const PlaceSetup &p_setup, DrawBlock &r_blk, const Vector4i &p_key, float p_span) {
	_draw_block_free_nodes(r_blk);
	const int pass = (p_key.x >> 22) & DRAW_PASS_MASK;
	uint32_t used = 0;
	for (KeyValue<uint32_t, DrawBlock::Member> &kv : r_blk.members) {
		kv.value.slot = used;
		kv.value.cap = _draw_block_member_cap(kv.value.xforms.size());
		used += kv.value.cap;
	}
	// Spare for tiles that join (a tile fits about as many records as a member already holds).
	const uint32_t capacity = used + MAX(used / 4, 64u);
	Vector<float> data;
	data.resize(capacity * DRAW_BLOCK_STRIDE);
	float *w = data.ptrw();
	_draw_block_hidden_records(w + used * DRAW_BLOCK_STRIDE, capacity - used);
	for (const KeyValue<uint32_t, DrawBlock::Member> &kv : r_blk.members) {
		// The room each member's range keeps past its records.
		_draw_block_hidden_records(w + (kv.value.slot + kv.value.xforms.size()) * DRAW_BLOCK_STRIDE, kv.value.cap - kv.value.xforms.size());
	}
	bool first = true;
	r_blk.lod_bias = 0.0;
	for (KeyValue<uint32_t, DrawBlock::Member> &kv : r_blk.members) {
		if (kv.value.xforms.is_empty()) {
			continue;
		}
		_draw_block_prepare(r_blk, kv.value);
		memcpy(w + kv.value.slot * DRAW_BLOCK_STRIDE, kv.value.packed.ptr(), kv.value.packed.size() * sizeof(float));
		r_blk.aabb = first ? kv.value.box : r_blk.aabb.merge(kv.value.box);
		r_blk.lod_bias = MAX(r_blk.lod_bias, kv.value.bias);
		first = false;
	}
	// The node and its ranges as a cell's (_cell_node()), its MultiMesh then sized to the slots.
	MultiMeshInstance3D *mmi = _draw_block_node(p_setup, p_key, r_blk.draw_mesh, p_span, LocalVector<Transform3D>(), LocalVector<Color>(), (p_key.x & DRAW_BLOCK_PARENT) ? "bp" : "b");
	r_blk.mm = mmi->get_multimesh();
	r_blk.mm->set_instance_count(capacity);
	r_blk.mm->set_custom_aabb(r_blk.aabb);
	RS::get_singleton()->multimesh_set_buffer(r_blk.mm->get_rid(), data);
	r_blk.capacity = capacity;
	r_blk.free_ranges.clear();
	r_blk.free_ranges.push_back(Vector2i(used, capacity - used));
	mmi->set_lod_record_scale(r_blk.lod_bias);
	// Its records live on the GPU only (no CPU copy, which reading one would fetch back with a stall): queries read
	// the members (_draw_block_records()).
	mmi->set_meta(SNAME("draw_block"), p_key);
	_add_cell(mmi);
	r_blk.nodes.push_back(mmi);
	_draw_block_node_added(mmi, pass, r_blk.draw_mesh);
	draw_block_nodes_built++;
	block_frame_rebuilds++;
}

void VegetationField3D::_draw_blocks_flush(const PlaceSetup *p_setup) {
	const PlaceSetup &setup = p_setup ? *p_setup : (placed_setup_valid ? placed_setup : stream_setup);
	if ((draw_blocks_dirty.is_empty() && draw_blocks_rebuild.is_empty()) || (!p_setup && !placed_setup_valid && !stream_setup_valid)) {
		return;
	}
	const float ts = setup.tile_size;
	const int n = MAX(1, int(Math::round(draw_block_size / ts)));
	// Streaming keeps rebuilds within a budget a frame; populate() (p_setup) and still shots build everything at once
	// (a still is taken from the blocks, never from members waiting in cells).
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const bool budgeted = p_setup == nullptr && !still_shot;
	auto over_budget = [&]() {
		return budgeted && OS::get_singleton()->get_ticks_usec() - t0 > DRAW_BLOCK_BUDGET_USEC;
	};
	// Builds one node of p_records (or, a fading form under 64 records, a node per member: the renderer fades a
	// MultiMesh of fewer as a whole, by its centre, so a block would swap forms all at once).
	auto build = [&](DrawBlock &r_blk, const Vector4i &p_key, const LocalVector<const DrawBlock::Member *> &p_members, uint32_t p_total, float p_span) {
		const int pass = (p_key.x >> 22) & DRAW_PASS_MASK;
		LocalVector<Transform3D> xforms;
		LocalVector<Color> customs;
		xforms.reserve(p_total);
		customs.reserve(p_total);
		for (const DrawBlock::Member *m : p_members) {
			for (uint32_t i = 0; i < m->xforms.size(); i++) {
				xforms.push_back(m->xforms[i]);
				customs.push_back(m->customs[i]);
			}
		}
		MultiMeshInstance3D *mmi = _draw_block_node(setup, p_key, r_blk.draw_mesh, p_span, xforms, customs, (p_key.x & DRAW_BLOCK_PARENT) ? "bp" : "b");
		_add_cell(mmi);
		r_blk.nodes.push_back(mmi);
		_draw_block_node_added(mmi, pass, r_blk.draw_mesh);
		draw_block_nodes_built++;
	};
	// A member drawn in a cell of its own (as before blocks) until its block is rebuilt with it.
	auto overflow = [&](DrawBlock &r_blk, const Vector4i &p_key, DrawBlock::Member &r_member, float p_span) {
		const int pass = (p_key.x >> 22) & DRAW_PASS_MASK;
		MultiMeshInstance3D *mmi = _draw_block_node(setup, p_key, r_blk.draw_mesh, p_span, r_member.xforms, r_member.customs, "o");
		_add_cell(mmi);
		_draw_block_node_added(mmi, pass, r_blk.draw_mesh);
		r_member.overflow = mmi;
		block_frame_overflow++;
		if (draw_blocks_active && !r_blk.rebuild_queued) {
			r_blk.rebuild_queued = true;
			draw_blocks_rebuild.push_back(p_key);
		}
	};
	if (placed_setup_valid && !draw_blocks_active) {
		// populate()'s blocks while rays trace them (_draw_blocks_split()): a cell per member.
		for (const Vector4i &key : draw_blocks_dirty) {
			DrawBlock *blk = draw_blocks.getptr(key);
			if (!blk) {
				continue;
			}
			blk->dirty = false;
			for (MultiMeshInstance3D *mmi : blk->released_nodes) {
				_draw_block_node_free(mmi);
			}
			blk->released_nodes.clear();
			blk->released.clear();
			if (blk->members.is_empty()) {
				_draw_block_free_nodes(*blk);
				draw_blocks.erase(key);
				continue;
			}
			for (KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
				if (!kv.value.overflow) {
					overflow(*blk, key, kv.value, ts);
				}
			}
		}
		draw_blocks_dirty.clear();
		return;
	}
	auto slotted_ok = [&](const DrawBlock &p_blk) {
#ifdef VEGETATION_HAS_TREE_WIND
		if (TreeWind3D::get_mesh_bone_count(p_blk.draw_mesh) > 0) {
			return false; // Rest records with bones (TreeWind3D::fill_rest()): built whole.
		}
#endif
		return true;
	};
	auto parent_of = [](const Vector4i &p_key) {
		return Vector4i(p_key.x | DRAW_BLOCK_PARENT, int(Math::floor(double(p_key.y) / DRAW_BLOCK_FAN)), int(Math::floor(double(p_key.z) / DRAW_BLOCK_FAN)), p_key.w);
	};
	LocalVector<Vector4i> parents;
	HashMap<Vector4i, LocalVector<uint32_t>> parent_children; // the children of each parent whose records changed
	// Blocks first: one with enough records for per-record fades and culling is drawn on its own; a sparse one (a
	// species a few plants a block) joins its parent, DRAW_BLOCK_FAN blocks a side, drawn as one.
	for (const Vector4i &key : draw_blocks_dirty) {
		DrawBlock *blk = draw_blocks.getptr(key);
		if (!blk || (key.x & DRAW_BLOCK_PARENT)) {
			continue;
		}
		blk->dirty = false;
		const bool was_sparse = blk->sparse;
		blk->total = 0;
		for (const KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
			blk->total += kv.value.xforms.size();
		}
		const int s = key.x & 0xFFF;
		const bool gone = blk->total == 0 || s >= int(setup.species.size()) || setup.species[s].sp.is_null();
		blk->sparse = !gone && blk->total < MM_RECORDS_PER_RECORD_FADE;
		if (was_sparse || blk->sparse) {
			const Vector4i p = parent_of(key);
			if (!parents.has(p)) {
				parents.push_back(p);
				parent_children.insert(p, LocalVector<uint32_t>());
			}
			// The child's index in its parent: its member key there.
			const int cx = key.y - p.y * DRAW_BLOCK_FAN;
			const int cz = key.z - p.z * DRAW_BLOCK_FAN;
			parent_children[p].push_back(uint32_t(cx + cz * DRAW_BLOCK_FAN));
		}
		if (gone || blk->sparse || !slotted_ok(*blk)) {
			_draw_block_free_nodes(*blk);
			if (gone) {
				blk->rebuild_queued = false; // Dropped from draw_blocks_rebuild below (its key no longer found).
				draw_blocks.erase(key);
				continue;
			}
			if (blk->sparse) {
				continue;
			}
			LocalVector<const DrawBlock::Member *> members;
			for (const KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
				members.push_back(&kv.value);
			}
			build(*blk, key, members, blk->total, ts * n);
			continue;
		}
		if (blk->mm.is_null()) {
			for (MultiMeshInstance3D *mmi : blk->released_nodes) {
				_draw_block_node_free(mmi); // Members gone while all waited in cells.
			}
			blk->released_nodes.clear();
			blk->released.clear();
			// First drawn as a block (or back from its parent): built now unless the budget is spent, its members in
			// cells meanwhile. Back from its parent it must be built now: the parent drops it this flush.
			if (!over_budget() || was_sparse) {
				_draw_block_build_slotted(setup, *blk, key, ts * n);
			} else {
				for (KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
					if (!kv.value.overflow) {
						overflow(*blk, key, kv.value, ts);
					}
				}
			}
			continue;
		}
		// The members gone: their ranges hidden, their cells freed; the new ones into free ranges.
		for (const Vector2i &r : blk->released) {
			_draw_block_hide(*blk, r);
		}
		blk->released.clear();
		for (MultiMeshInstance3D *mmi : blk->released_nodes) {
			_draw_block_node_free(mmi);
		}
		blk->released_nodes.clear();
		LocalVector<DrawBlock::Member *> unplaced;
		for (KeyValue<uint32_t, DrawBlock::Member> &kv : blk->members) {
			if (kv.value.slot != UINT32_MAX || kv.value.overflow) {
				continue;
			}
			if (_draw_block_place(*blk, kv.value)) {
				block_frame_patches++;
			} else {
				unplaced.push_back(&kv.value);
			}
		}
		if (unplaced.is_empty()) {
			continue;
		}
		if (!over_budget()) {
			_draw_block_build_slotted(setup, *blk, key, ts * n); // Packed again, with spare.
		} else {
			for (DrawBlock::Member *m : unplaced) {
				overflow(*blk, key, *m, ts);
			}
		}
	}
	draw_blocks_dirty.clear();
	// Blocks waiting with members in cells, oldest first, as the budget allows.
	uint32_t done = 0;
	while (done < draw_blocks_rebuild.size() && !over_budget()) {
		const Vector4i key = draw_blocks_rebuild[done++];
		DrawBlock *blk = draw_blocks.getptr(key);
		if (!blk || !blk->rebuild_queued) {
			continue;
		}
		blk->rebuild_queued = false;
		if (blk->sparse || blk->members.is_empty()) {
			continue;
		}
		_draw_block_build_slotted(setup, *blk, key, (key.x & DRAW_BLOCK_PARENT) ? ts * n * DRAW_BLOCK_FAN : ts * n);
	}
	if (done > 0) {
		LocalVector<Vector4i> rest;
		for (uint32_t i = done; i < draw_blocks_rebuild.size(); i++) {
			rest.push_back(draw_blocks_rebuild[i]);
		}
		draw_blocks_rebuild = rest;
	}
	// Parents: a sparse child's records are one member of its parent's slotted MultiMesh, rewritten when it changes.
	for (const Vector4i &p : parents) {
		DrawBlock *par = draw_blocks.getptr(p);
		if (!par) {
			par = &draw_blocks.insert(p, DrawBlock())->value;
		}
		par->dirty = false;
		const Vector4i base(p.x & ~DRAW_BLOCK_PARENT, p.y * DRAW_BLOCK_FAN, p.z * DRAW_BLOCK_FAN, p.w);
		for (int dz = 0; dz < DRAW_BLOCK_FAN && par->draw_mesh.is_null(); dz++) {
			for (int dx = 0; dx < DRAW_BLOCK_FAN; dx++) {
				const DrawBlock *child = draw_blocks.getptr(Vector4i(base.x, base.y + dx, base.z + dz, base.w));
				if (child && child->draw_mesh.is_valid()) {
					par->draw_mesh = child->draw_mesh;
					break;
				}
			}
		}
		const float span = ts * n * DRAW_BLOCK_FAN;
		if (par->draw_mesh.is_null() || !slotted_ok(*par)) {
			// Built whole from every sparse child.
			_draw_block_free_nodes(*par);
			par->members.clear();
			LocalVector<const DrawBlock::Member *> members;
			uint32_t total = 0;
			for (int dz = 0; dz < DRAW_BLOCK_FAN; dz++) {
				for (int dx = 0; dx < DRAW_BLOCK_FAN; dx++) {
					const DrawBlock *child = draw_blocks.getptr(Vector4i(base.x, base.y + dx, base.z + dz, base.w));
					if (!child || !child->sparse) {
						continue;
					}
					for (const KeyValue<uint32_t, DrawBlock::Member> &kv : child->members) {
						members.push_back(&kv.value);
					}
					total += child->total;
				}
			}
			if (total == 0) {
				draw_blocks.erase(p);
				continue;
			}
			build(*par, p, members, total, span);
			continue;
		}
		for (uint32_t idx : parent_children[p]) {
			DrawBlock::Member *old_member = par->members.getptr(idx);
			if (old_member) {
				if (old_member->slot != UINT32_MAX && par->mm.is_valid()) {
					_draw_block_hide(*par, Vector2i(old_member->slot, old_member->cap));
				}
				if (old_member->overflow) {
					_draw_block_node_free(old_member->overflow);
				}
				par->members.erase(idx);
			}
			const DrawBlock *child = draw_blocks.getptr(Vector4i(base.x, base.y + int(idx % DRAW_BLOCK_FAN), base.z + int(idx / DRAW_BLOCK_FAN), base.w));
			if (!child || !child->sparse || child->total == 0) {
				continue;
			}
			DrawBlock::Member &m = par->members.insert(idx, DrawBlock::Member())->value;
			m.xforms.reserve(child->total);
			m.customs.reserve(child->total);
			for (const KeyValue<uint32_t, DrawBlock::Member> &kv : child->members) {
				for (uint32_t i = 0; i < kv.value.xforms.size(); i++) {
					m.xforms.push_back(kv.value.xforms[i]);
					m.customs.push_back(kv.value.customs[i]);
				}
			}
		}
		if (par->members.is_empty()) {
			_draw_block_free_nodes(*par);
			par->rebuild_queued = false;
			draw_blocks.erase(p);
			continue;
		}
		par->total = 0;
		for (const KeyValue<uint32_t, DrawBlock::Member> &kv : par->members) {
			par->total += kv.value.xforms.size();
		}
		if (par->mm.is_null()) {
			if (!over_budget()) {
				_draw_block_build_slotted(setup, *par, p, span);
			} else {
				for (KeyValue<uint32_t, DrawBlock::Member> &kv : par->members) {
					if (!kv.value.overflow) {
						overflow(*par, p, kv.value, ts * n);
					}
				}
			}
			continue;
		}
		LocalVector<DrawBlock::Member *> unplaced;
		for (KeyValue<uint32_t, DrawBlock::Member> &kv : par->members) {
			if (kv.value.slot != UINT32_MAX || kv.value.overflow) {
				continue;
			}
			if (_draw_block_place(*par, kv.value)) {
				block_frame_patches++;
			} else {
				unplaced.push_back(&kv.value);
			}
		}
		if (unplaced.is_empty()) {
			continue;
		}
		if (!over_budget()) {
			_draw_block_build_slotted(setup, *par, p, span);
		} else {
			for (DrawBlock::Member *m : unplaced) {
				overflow(*par, p, *m, ts * n);
			}
		}
	}
}

void VegetationField3D::_draw_block_node_added(MultiMeshInstance3D *p_node, int p_pass, const Ref<Mesh> &p_draw_mesh) {
	if ((p_pass == DRAW_PASS_FAR || p_pass == DRAW_PASS_FAR_SWAPPED) && p_draw_mesh->has_meta(SNAME("impostor_of"))) {
		impostor_cells.push_back(p_node);
		impostor_meshes.push_back(p_draw_mesh);
		if (impostors_traced) {
			p_node->get_multimesh()->set_mesh(p_draw_mesh->get_meta(SNAME("impostor_of")));
		}
	}
}

void VegetationField3D::_draw_block_node_free(MultiMeshInstance3D *p_node) {
	const int64_t idx = impostor_cells.find(p_node);
	if (idx >= 0) {
		impostor_cells.remove_at_unordered(idx);
		impostor_meshes.remove_at_unordered(idx); // Same swap: the lists stay paired.
	}
	if (p_node->get_parent()) {
		p_node->get_parent()->remove_child(p_node);
	}
	memdelete(p_node);
}

void VegetationField3D::_draw_blocks_clear() {
	for (KeyValue<Vector4i, DrawBlock> &kv : draw_blocks) {
		_draw_block_free_nodes(kv.value);
	}
	draw_blocks.clear();
	draw_blocks_dirty.clear();
	draw_blocks_rebuild.clear();
	LocalVector<uint64_t> lazy;
	for (const KeyValue<uint64_t, LazyNear> &kv : lazy_near) {
		if (kv.value.in_block) {
			lazy.push_back(kv.key);
		}
	}
	for (uint64_t k : lazy) {
		lazy_near.erase(k);
	}
	for (KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		for (TileSpecies &held : kv.value->held) {
			held.blocks.clear();
		}
	}
}

void VegetationField3D::_draw_blocks_recommit() {
	const bool want = _draw_blocks_wanted();
	if (want == draw_blocks_active) {
		return;
	}
	if (!streaming) {
		if (placed_setup_valid) {
			draw_blocks_active = want;
			_draw_blocks_split();
		}
		return;
	}
	draw_blocks_active = want;
	if (!stream_setup_valid) {
		return;
	}
	// Every committed species of every tile again, the new nodes before the old go, in one frame.
	for (KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		StreamTile *t = kv.value;
		for (TileSpecies &held : t->held) {
			if (!held.committed) {
				continue;
			}
			LocalVector<MultiMeshInstance3D *> fresh;
			LocalVector<BlockRef> fresh_blocks;
			_commit_species(stream_setup, t->out, held.species, fresh, held.keep, &fresh_blocks);
			_stream_free_species(held);
			held.nodes = std::move(fresh);
			held.blocks = std::move(fresh_blocks);
			held.committed = true;
			held.density = quality_density;
		}
	}
	_draw_blocks_flush();
}

// A populated field's blocks taken apart (draw_blocks_active off: rays trace it, or a gpu_driven setting changed) or put
// together again, from the members they keep: the path tracer swaps a near mesh by its MultiMesh's centre and sizes its
// merged structures by the cells.
void VegetationField3D::_draw_blocks_split() {
	LocalVector<Vector4i> parents;
	draw_blocks_dirty.clear();
	draw_blocks_rebuild.clear();
	for (KeyValue<Vector4i, DrawBlock> &kv : draw_blocks) {
		_draw_block_free_nodes(kv.value);
		kv.value.rebuild_queued = false;
		kv.value.sparse = false;
		if (kv.key.x & DRAW_BLOCK_PARENT) {
			parents.push_back(kv.key);
			continue;
		}
		kv.value.dirty = true;
		draw_blocks_dirty.push_back(kv.key);
	}
	for (const Vector4i &k : parents) {
		draw_blocks.erase(k);
	}
	_draw_blocks_flush(&placed_setup);
}

Dictionary VegetationField3D::get_stream_frame_stats() const {
	// The last streamed frame's main-thread cost: tile placement and commits, then the draw blocks rebuilt.
	Dictionary d;
	d["stream_ms"] = double(stream_frame_usec) / 1000.0;
	d["blocks_ms"] = double(block_frame_usec) / 1000.0;
	d["block_nodes"] = block_frame_nodes;
	d["block_patches"] = block_frame_patches;
	d["block_overflow"] = block_frame_overflow;
	d["block_rebuilds"] = block_frame_rebuilds;
	d["block_waiting"] = draw_blocks_rebuild.size();
	return d;
}

void VegetationField3D::set_draw_block_size(float p_size) {
	const float old = draw_block_size;
	draw_block_size = MAX(p_size, 0.0f);
	// Blocks of another size: the old blocks go and every committed tile joins the new ones in the same call
	// (_draw_blocks_recommit() recommits and flushes), so block-only species never wait for a restream. Size 0: the
	// recommit returns the tiles to their cells. populate() fields keep their blocks until they populate again.
	if (streaming && draw_blocks_active && draw_block_size > 0.0f && draw_block_size != old) {
		_draw_blocks_clear();
		draw_blocks_active = false;
	}
	_draw_blocks_recommit();
}

// The quality levels' undergrowth (rendering/vegetation/undergrowth_density): every plant is still placed, so shade,
// litter and what grows beside what stay the same at every level, but only the first share of them by their blue-noise
// rank is drawn. The kept ones' ranks are stretched back over 0 to 1, so the thinning by distance takes the same share
// of them as at full density. A plant of rank 0 (surveyed, or a mound's own) always stays.
static _FORCE_INLINE_ bool _quality_keeps(Color &r_custom, float p_share) {
	const float whole = Math::floor(r_custom.r);
	const float rank = (r_custom.r - whole) / p_share;
	r_custom.r = whole + MIN(rank, 0.999f);
	return rank < 1.0f;
}

// Streamed tiles are committed again at it, by priority, within the frame's budget;
// a field placed at once (populate()) keeps no undrawn plants to bring back, and takes it when it is next populated.
void VegetationField3D::_follow_quality_density() {
	const float share = CLAMP(float(GLOBAL_GET_CACHED(float, "rendering/vegetation/undergrowth_density")), 0.05f, 1.0f);
	if (share != quality_density) {
		print_verbose(vformat("VegetationField3D \"%s\": undergrowth quality density %.2f -> %.2f.", get_name(), quality_density, share));
		quality_density = share;
	}
}

void VegetationField3D::_commit_species(const PlaceSetup &p_setup, const TileOut &p_tile, int p_species, LocalVector<MultiMeshInstance3D *> &r_nodes, float p_max_rank, LocalVector<BlockRef> *r_blocks) {
	const PlaceSpecies &ps = p_setup.species[p_species];
	if (ps.sp.is_null() || ps.meshes.is_empty()) {
		return;
	}
	const TileOut::Species &so = p_tile.species[p_species];
	const float share = ps.density_scaled ? quality_density : 1.0f;
	const float range = ps.range;
	const float reach = MAX(ps.reach, range);
	const float near_range = ps.sp->get_near_range();
	// Cells for the near swap: a quarter of the swap distance, at least 4 m. A species with a range is cut too where
	// tiles are big against it, into cells of its range (at least 16 m: cells are draw calls), and every cell is kept
	// a half diagonal past the range, so a tile next to the camera is not cut at once.
	const float near_cell = MAX(near_range * 0.25f, 4.0f);
	const float range_cell = range > 0.0f ? MAX(range, 16.0f) : 0.0f;
	// Small items (PlantSpecies.detail_size): the path tracer instances their shared shapes (vegetation_detail.h).
	const bool detail = ps.sp->get_detail_size() > 0.0f;
	const int tx = p_tile.tile.x;
	const int tz = p_tile.tile.y;
	const int s = p_species;
	for (int v = 0; v < int(so.xforms.size()); v++) {
		if (so.xforms[v].is_empty()) {
			continue;
		}
		const Ref<Mesh> &mesh = ps.meshes[v % ps.meshes.size()];
		if (mesh.is_null()) {
			continue;
		}
		Ref<Mesh> near_mesh;
		if (near_range > 0.0f && ps.near_meshes.size() > 0) {
			near_mesh = ps.near_meshes[v % ps.near_meshes.size()];
		}
		// Near meshes on demand: cells as for a near mesh, the far pass only for now
		// (_lazy_near_update() adds the near cells as the camera comes close).
		Object *near_source = near_range > 0.0f && ps.near_meshes.is_empty() ? ps.sp->get_near_mesh_source() : nullptr;
		// Godot's visibility range measures to the centre of the whole MultiMesh, so a
		// species with a near mesh is cut into small cells: the swap then happens a few
		// plants at a time instead of a whole tile at once.
		const float ts = p_setup.tile_size;
		float cell_size = ts;
		if (near_mesh.is_valid() || near_source) {
			cell_size = near_cell;
		}
		if (range_cell > 0.0f) {
			cell_size = MIN(cell_size, range_cell);
		}
		// Heavy meshes (trees): Godot picks a MultiMesh's mesh LOD by the distance from the camera to the whole
		// MultiMesh's box (zero inside it; RenderForwardClustered::_fill_render_list), so a camera inside a big tile
		// draws every tree in it at full detail. Cut into cells by the tile's distance (_heavy_cell()), as instanced
		// foliage elsewhere picks its LOD per cluster of instances (Unreal's hierarchical instanced meshes).
		const float heavy_cell = _heavy_cell(ps, Vector2i(tx, tz), ts);
		if (heavy_cell > 0.0f) {
			cell_size = MIN(cell_size, heavy_cell);
		}
		const int cells = CLAMP(int(Math::ceil(ts / cell_size)), 1, 16);
		// Trees in draw blocks: each cell's trees are a member of every form's block. The cells stay what path tracing
		// takes a populated field's blocks apart into, and what a near mesh on demand (its ice, its season) goes by.
		const bool tree_block = r_blocks && draw_blocks_active && _tree_blocks(ps, mesh);
		const Vector2 tile_origin = Vector2(tx * ts, tz * ts);
		// Trees (meta far_widen, trees.md 9a): the tail's survivors grown in their transforms instead of the plant
		// shader's vegetation_far_scale(), by the keep this tile was committed for (min(1/sqrt(keep), 1.6), the
		// cover held as the ranks thin; Cook et al. 2007): across by the full factor, up by a third of it so the
		// skyline does not rise. Per tile, rebuilt with the tile as the camera comes closer; a tree's surfaces then
		// need no camera-dependent vertex capture in the path tracer.
		Basis widen;
		if (ps.far_widen && p_max_rank < 1.0f) {
			// By the tail alone, as the shader's (vegetation review, 20 Nov): the committed keep includes the fade over
			// the reach's last quarter, so the distance it was committed for is found from it (keep falls with
			// distance) and the tail taken there.
			const float k = MAX((p_max_rank - 0.02f) / 1.12f, 1e-4f);
			float lo = 0.5f * range, hi = MAX(reach, lo);
			for (int it = 0; it < 24; it++) {
				const float mid = 0.5f * (lo + hi);
				if (_far_keep(range, reach, mid) > k) {
					lo = mid;
				} else {
					hi = mid;
				}
			}
			const float d0 = 0.5f * range, dk = MAX(0.5f * (lo + hi), d0);
			const float f = MIN(dk / d0, 1.6f); // min(1/sqrt(tail), 1.6), tail = (d0/d)^2.
			widen = Basis::from_scale(Vector3(f, Math::lerp(1.0f, f, 0.33f), f));
		}
		LocalVector<LocalVector<uint32_t>> buckets;
		buckets.resize(cells * cells);
		for (uint32_t i = 0; i < so.xforms[v].size(); i++) {
			bool extra = false;
			Color custom = so.customs[v][i];
			if (share < 1.0f && !_quality_keeps(custom, share)) {
				continue;
			}
			if (p_max_rank < 1.0f && Math::fmod(custom.r, 1.0f) >= p_max_rank) {
				// Thinned out at the tile's distance (the far tail), unless a tree's crown breaks the skyline from the
				// camera (trees.md 9c): ridgeline silhouettes against the sky are what reads of a far forest, and a
				// thinned ridge shows gaps there first.
				if (!(ps.far_top > 0.0f && stream_eye_valid && p_setup.map && _on_skyline(p_setup.map, stream_eye, p_setup.global_xf.xform(so.xforms[v][i].xform(Vector3(0.0f, ps.far_top, 0.0f)))))) {
					continue;
				}
				extra = true;
			}
			// A surveyed tree (rank 0) is never thinned, so it does not widen for the thinned ones either: it keeps the
			// size it was surveyed at.
			extra = extra || Math::fmod(custom.r, 1.0f) == 0.0f;
			const Vector3 o = p_setup.global_xf.xform(so.xforms[v][i].origin);
			const int cx = CLAMP(int((o.x - tile_origin.x) / ts * cells), 0, cells - 1);
			const int cz = CLAMP(int((o.z - tile_origin.y) / ts * cells), 0, cells - 1);
			// A kept skyline tree (or a surveyed one) is marked (top bit): it stands as it is, not widened for the tail it is not part of.
			buckets[cz * cells + cx].push_back(extra ? (i | 0x80000000u) : i);
		}
		// Draw blocks (raster): a tile that would be one cell joins its block's MultiMesh instead, and so do trees,
		// whose cells were only cut for the renderer to swap, end and pick levels of detail by (_tree_blocks()): each
		// plant does those by its own distance there (as blocks, the bamboo shot's near shrubs moved off the frame drawn
		// from cells, 20.0 dB worst tile against the cells' 24.4: a cell under 64 records fades whole, by its centre).
		const bool to_block = tree_block || (r_blocks && draw_blocks_active && cells == 1 && near_mesh.is_null() && !near_source && heavy_cell <= 0.0f && !(ps.far_hull_range > 0.0f && mesh->has_meta(SNAME("tree_far_hull"))));
		for (int b = 0; b < cells * cells; b++) {
			if (buckets[b].is_empty()) {
				continue;
			}
			// Trees past far_hull_range: their crown hulls (trees.md 9b), a third pass.
			const Ref<Mesh> hull_mesh = _hull_drawn(ps, mesh, tree_block ? ts : ts / cells) ? Ref<Mesh>(mesh->get_meta(SNAME("tree_far_hull"))) : Ref<Mesh>();
			LocalVector<Transform3D> bx;
			LocalVector<Color> bc;
			for (uint32_t bi : buckets[b]) {
				const uint32_t i = bi & 0x7fffffffu;
				Transform3D x = so.xforms[v][i];
				if (!(bi & 0x80000000u)) {
					x.basis = x.basis * widen;
				}
				Color custom = so.customs[v][i];
				if (share < 1.0f) {
					_quality_keeps(custom, share);
				}
				bx.push_back(x);
				bc.push_back(custom);
			}
			for (int pass = 0; pass < 3; pass++) {
				const bool near_pass = pass == 1;
				const bool hull_pass = pass == 2;
				if ((near_pass && near_mesh.is_null()) || (hull_pass && hull_mesh.is_null())) {
					continue;
				}
				const Ref<Mesh> draw_mesh = hull_pass ? hull_mesh : (near_pass ? near_mesh : mesh);
				if (to_block) {
					const int n = MAX(1, int(Math::round(draw_block_size / ts)));
					const Vector4i key(s | (v << 12) | (pass << 22), int(Math::floor(double(tx) / n)), int(Math::floor(double(tz) / n)), 0);
					BlockRef ref = _draw_block_add(key, draw_mesh, bx, bc);
					if (near_source && pass == DRAW_PASS_FAR) {
						LazyNear cell;
						cell.in_block = true;
						cell.far_ref = ref;
						cell.far_mesh = draw_mesh;
						cell.source = near_source->get_instance_id();
						cell.key = ps.sp->get_near_mesh_key();
						cell.variant = v;
						cell.range = near_range;
						for (const Transform3D &x : bx) {
							cell.centre += p_setup.global_xf.xform(x.origin);
						}
						cell.centre /= MAX(int(bx.size()), 1);
						cell.xforms = bx;
						cell.customs = bc;
						has_near_swap = true;
						ref.lazy = LAZY_BLOCK | ++draw_block_serial;
						lazy_near.insert(ref.lazy, cell);
					}
					r_blocks->push_back(ref);
					continue;
				}
				const String name = cells > 1 || hull_pass ? vformat("Plants%s_%d_%d_%d_%d_%d", near_pass ? "Near" : (hull_pass ? "Hull" : ""), s, v, tx, tz, b) : vformat("Plants_%d_%d_%d_%d", s, v, tx, tz);
				MultiMeshInstance3D *mmi = _cell_node(p_setup, s, v, pass, draw_mesh, near_mesh.is_valid(), hull_mesh.is_valid(), ts / cells, bx, bc, name);
				_add_cell(mmi);
				r_nodes.push_back(mmi);
				if (hull_pass) {
					continue;
				}
				if (near_source) {
					has_near_swap = true;
					LazyNear cell;
					cell.far = mmi;
					cell.source = near_source->get_instance_id();
					cell.key = ps.sp->get_near_mesh_key();
					cell.variant = v;
					cell.range = near_range;
					for (const Transform3D &x : bx) {
						cell.centre += p_setup.global_xf.xform(x.origin);
					}
					cell.centre /= MAX(int(bx.size()), 1);
					cell.xforms = bx;
					cell.customs = bc;
					lazy_near.insert(mmi->get_instance_id(), cell);
				}
				if (!near_pass && draw_mesh->has_meta(SNAME("impostor_of"))) {
					impostor_cells.push_back(mmi);
					impostor_meshes.push_back(draw_mesh);
					if (impostors_traced) {
						mmi->get_multimesh()->set_mesh(draw_mesh->get_meta(SNAME("impostor_of")));
					}
				}
			}
		}
	}
	// Past the range: the plants' leaf cover as larger, fewer leaves, so tall cover keeps its volume and silhouette
	// instead of dropping to the ground's colour (far_volume). A streaming field has none: its plants go on, thinned,
	// to their reach, where its tiles let a species go; the ground's far colour and the far shell are what is past it.
	if (far_volume && !streaming && range > 0.0f && far_volume_range > range) {
		MultiMeshInstance3D *mmi = _far_volume_node(p_setup, p_tile, p_species);
		if (mmi) {
			_add_cell(mmi);
			r_nodes.push_back(mmi);
		}
	}
}

// Far plants as volume (docs/ideas/vegetation.md, "Far plants as volume"): a plant past its range as a few leaf-like
// triangles that hold its leaf cover, plain geometry so raster and path tracing see the same thing. The stochastic
// simplification of aggregate detail (Cook, Halstead, Planck and Ryu 2007): fewer, larger elements of the same area,
// about FAR_LEAF_PIXELS wide where they begin (wider in shrubs of over MAX_LEAVES). The leaf cover is a density over an ellipsoid on the plant's foot,
// thickest at its middle; the elements' places, tilts and turns are hashed. A level of detail for each doubling of the
// distance keeps a quarter of them at twice the size. Colour: the species' far colour, darker down inside the plant.
// One mesh a plant mesh, p_half and p_height its ellipsoid's radius and height in metres.
Ref<ArrayMesh> VegetationField3D::_far_leaf_mesh(const Color &p_color, float p_half, float p_height, float p_begin) const {
	constexpr float FAR_LEAF_PIXELS = 4.0f;
	constexpr float PIXEL_ANGLE = 0.00107f; // rad: a 1080 line picture, 60 degrees high.
	constexpr float EXTINCTION = 1.5f; // Per metre at the middle of a plant whose far colour covers the ground whole.
	constexpr int MIN_LEAVES = 4;
	constexpr int MAX_LEAVES = 256;
	const float ry = 0.5f * p_height;
	// Elements that face every way hide half their area, so the leaf area in a cubic metre is twice the extinction, here
	// EXTINCTION x cover x (1 - d2), whose mean over an ellipsoid is 2/5 of its middle.
	const float volume = 4.0f / 3.0f * float(Math::PI) * p_half * p_half * ry;
	const float area = 2.0f * EXTINCTION * p_color.a * 0.4f * volume;
	const float shape = 0.25f * Math::sqrt(3.0f); // An equilateral triangle's area over its edge squared.
	const float widest = MIN(far_volume_cell, FAR_LEAF_PIXELS * PIXEL_ANGLE * p_begin);
	const int count = CLAMP(int(Math::ceil(area / (shape * widest * widest))), MIN_LEAVES, MAX_LEAVES);
	const float leaf = Math::sqrt(area / (count * shape)); // An element's edge, m.
	uint32_t h = hash_murmur3_one_float(p_height, hash_murmur3_one_float(p_half));
	auto rnd = [&h]() {
		h = hash_murmur3_one_32(0x9e3779b9u, h);
		return float(hash_fmix32(h) & 0xffffff) / float(0x1000000);
	};
	struct Leaf {
		Vector3 at;
		Vector3 normal;
		float turn = 0.0f;
		float shade = 1.0f;
	};
	LocalVector<Leaf> leaves;
	for (int n = 0; n < count; n++) {
		// A direction, then a radius with density r2 (1 - r2), by rejection (its peak is 1/4).
		const float up = rnd() * 2.0f - 1.0f;
		const float turn = rnd() * float(Math::TAU);
		const float flat = Math::sqrt(MAX(1.0f - up * up, 0.0f));
		float r = 0.7f;
		for (int k = 0; k < 8; k++) {
			const float t = rnd();
			if (rnd() * 0.25f < t * t * (1.0f - t * t)) {
				r = t;
				break;
			}
		}
		const Vector3 dir(flat * Math::cos(turn), up, flat * Math::sin(turn));
		const float y = ry * (1.0f + up * r);
		const float tilt_x = rnd() - 0.5f;
		const float tilt_z = rnd() - 0.5f;
		Leaf l;
		l.at = Vector3(dir.x * r * p_half, y, dir.z * r * p_half);
		// Leaves face up and outwards, each a little its own way.
		l.normal = Vector3(dir.x * 0.6f + tilt_x, 0.6f + 0.3f * up, dir.z * 0.6f + tilt_z).normalized();
		l.turn = rnd() * float(Math::TAU);
		l.shade = 1.0f - 0.5f * MIN((p_height - y) / 0.9f, 1.0f); // The plant's own shade.
		leaves.push_back(l);
	}
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedColorArray colors;
	auto add = [&](const Leaf &p_leaf, float p_edge) {
		const Vector3 x = p_leaf.normal.cross(Vector3(Math::cos(p_leaf.turn), 0, Math::sin(p_leaf.turn))).normalized();
		const Vector3 y = p_leaf.normal.cross(x);
		const Color col(p_color.r * p_leaf.shade, p_color.g * p_leaf.shade, p_color.b * p_leaf.shade, 1.0f);
		const float out = p_edge / Math::sqrt(3.0f); // Centre to corner.
		for (int c = 0; c < 3; c++) {
			const float a = -c * float(Math::TAU) / 3.0f; // Clockwise seen from its front.
			verts.push_back(p_leaf.at + (x * Math::cos(a) + y * Math::sin(a)) * out);
			normals.push_back(p_leaf.normal);
			colors.push_back(col);
		}
	};
	PackedInt32Array indices;
	for (const Leaf &l : leaves) {
		add(l, leaf);
	}
	for (int k = 0; k < count * 3; k++) {
		indices.push_back(k);
	}
	Dictionary lods;
	uint32_t step = 4;
	float edge = leaf * 2.0f;
	for (float d = p_begin * 2.0f; d < far_volume_range && leaves.size() / step >= 2; d *= 2.0f) {
		PackedInt32Array lod;
		for (uint32_t n = 0; n < leaves.size(); n += step) {
			for (int c = 0; c < 3; c++) {
				lod.push_back(verts.size() + c);
			}
			add(leaves[n], edge);
		}
		lods[d * PIXEL_ANGLE] = lod; // Under a pixel from here.
		step *= 4;
		edge *= 2.0f;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), lods);
	mesh->surface_set_material(0, _far_leaf_mat());
	mesh->set_meta(SNAME("far_volume"), true);
	return mesh;
}

// A tile's plants of one species past their range: one mesh of far leaves for the species, made for the mean size of its
// meshes and fitted to each plant's own. nullptr where it has none tall and wide enough to stand out of the ground.
MultiMeshInstance3D *VegetationField3D::_far_volume_node(const PlaceSetup &p_setup, const TileOut &p_tile, int p_species) {
	const PlaceSpecies &ps = p_setup.species[p_species];
	if (ps.far_color.a <= 0.0f) {
		return nullptr;
	}
	const TileOut::Species &so = p_tile.species[p_species];
	const float begin = ps.range * 0.85f;
	LocalVector<Vector2> sizes; // Per mesh: its leaf ellipsoid's radius and height, m; zero without one.
	Vector2 mean;
	int counted = 0;
	for (const Ref<Mesh> &m : ps.meshes) {
		Vector2 size;
		if (m.is_valid()) {
			const AABB bb = _rest_aabb(m);
			size = Vector2(0.8f * 0.25f * (bb.size.x + bb.size.z), bb.get_end().y);
		}
		if (size.x > 0.0f && size.y >= far_volume_cell * 0.5f) { // Lower: the far colour carries it.
			mean += size;
			counted++;
		} else {
			size = Vector2();
		}
		sizes.push_back(size);
	}
	if (counted == 0) {
		return nullptr;
	}
	mean /= counted;
	LocalVector<Transform3D> xforms;
	for (uint32_t v = 0; v < so.xforms.size(); v++) {
		const Vector2 size = sizes[v % sizes.size()];
		if (size.x <= 0.0f) {
			continue;
		}
		const Basis fit = Basis::from_scale(Vector3(size.x / mean.x, size.y / mean.y, size.x / mean.x));
		for (uint32_t i = 0; i < so.xforms[v].size(); i++) {
			Color custom = so.customs[v][i];
			if (ps.density_scaled && quality_density < 1.0f && !_quality_keeps(custom, quality_density)) {
				continue;
			}
			if (2.0f * size.x * custom.b >= far_volume_cell) { // Thinner: likewise.
				Transform3D x = so.xforms[v][i];
				x.basis = x.basis * fit;
				xforms.push_back(x);
			}
		}
	}
	if (xforms.is_empty()) {
		return nullptr;
	}
	uint32_t key = hash_murmur3_one_float(ps.far_color.r, hash_murmur3_one_float(ps.far_color.g, hash_murmur3_one_float(ps.far_color.b, hash_murmur3_one_float(ps.far_color.a))));
	key = hash_murmur3_one_float(mean.x, hash_murmur3_one_float(mean.y, hash_murmur3_one_float(begin, key)));
	key = hash_murmur3_one_float(far_volume_cell, hash_murmur3_one_float(far_volume_range, key));
	Ref<ArrayMesh> &mesh = far_leaf_meshes[key];
	if (mesh.is_null()) {
		mesh = _far_leaf_mesh(ps.far_color, mean.x, mean.y, begin);
	}
	Ref<MultiMesh> mm;
	mm.instantiate();
	mm->set_transform_format(MultiMesh::TRANSFORM_3D);
	mm->set_mesh(mesh);
	mm->set_instance_count(xforms.size());
	for (uint32_t i = 0; i < xforms.size(); i++) {
		mm->set_instance_transform(i, xforms[i]);
	}
	MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
	mmi->set_name(vformat("FarVolume_%d_%d_%d", p_species, p_tile.tile.x, p_tile.tile.y));
	mmi->set_multimesh(mm);
	// Crossfades in while the plant shader thins the plants out, before their range.
	mmi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
	mmi->set_visibility_range_begin(begin);
	mmi->set_visibility_range_begin_margin(ps.range * 0.15f);
	mmi->set_visibility_range_end(far_volume_range);
	mmi->set_visibility_range_end_margin(far_volume_range * 0.1f);
	return mmi;
}

Ref<StandardMaterial3D> VegetationField3D::_far_leaf_mat() const {
	Ref<StandardMaterial3D> mat = far_leaf_material;
	if (mat.is_null()) {
		mat = _far_volume_mat()->duplicate();
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_DISABLED);
		mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED); // Single leaves, seen from either side.
		const_cast<VegetationField3D *>(this)->far_leaf_material = mat;
	}
	return mat;
}

Ref<StandardMaterial3D> VegetationField3D::_far_volume_mat() const {
	Ref<StandardMaterial3D> mat = far_volume_material;
	if (mat.is_null()) {
		mat.instantiate();
		mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		// A clump's margin thins out to the open ground: the vertex alpha is the stand's share there, kept by hashed
		// alpha testing (Wyman and McGuire 2017), a discard per fragment against a stable hash that the temporal
		// filter resolves to the share. Opaque, the far shell's clumps stood as hard-edged dark decals on the ground.
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_HASH);
		mat->set_roughness(1.0f);
		// A leaf canopy's own sheen is broken up in its gaps: a smooth surface's sheen (specular 0.5) lit the far
		// layer grey with the sky at grazing angles, over every meadow (as GrassField3D's far shell found).
		mat->set_specular(0.1f);
		mat->set_albedo(Color(far_shade, far_shade, far_shade).linear_to_srgb()); // The far match's darkening (far_match_view).
		const_cast<VegetationField3D *>(this)->far_volume_material = mat;
	}
	return mat;
}

// The far shell (far_shell): the plant cover as one surface draped over the ground, from where the streamed plants
// thin out to far_shell_range, in tiles of 32 x 32 cells: 64 m tiles (2 m cells) to 400 m, four times wider (8 m) to
// 1600 m, and four times again (32 m) past it, a few pixels a cell at 1080p each. A tile is built for the centre it
// was seen from (its inner edge rises out of the ground over a band there) and built again once the centre has moved
// a cell while it holds an edge.
namespace {
constexpr float FAR_SHELL_TILE = 64.0f;
constexpr int FAR_SHELL_LEVELS = 3;
constexpr float FAR_SHELL_SPLIT[FAR_SHELL_LEVELS - 1] = { 400.0f, 1600.0f };
constexpr int FAR_SHELL_CELLS = 32;
// The far trees of a plant survey: thinned past where a crown is two pixels of a 2160 line picture at a 50 degree
// field of view, and past fewer of them than this.
constexpr float FAR_KNOWN_ANGLE = 0.0008f;
constexpr uint32_t FAR_KNOWN_BUDGET = 262144;

uint32_t far_shell_hash(int p_x, int p_z, uint32_t p_salt) {
	return hash_murmur3_one_32(uint32_t(p_x), hash_murmur3_one_32(uint32_t(p_z), p_salt));
}

float far_shell_unit(uint32_t p_h, int p_shift) {
	return float((p_h >> p_shift) & 0xFFFFu) / 65535.0f;
}

// Value noise in [0, 1] on a lattice p_scale metres wide (smooth between its points), for the shell's patches.
float far_shell_noise(float p_x, float p_z, float p_scale, uint32_t p_salt) {
	const float gx = p_x / p_scale, gz = p_z / p_scale;
	const int ix = int(Math::floor(gx)), iz = int(Math::floor(gz));
	float fx = gx - ix, fz = gz - iz;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fz = fz * fz * (3.0f - 2.0f * fz);
	const float a = far_shell_unit(far_shell_hash(ix, iz, p_salt), 0), b = far_shell_unit(far_shell_hash(ix + 1, iz, p_salt), 0);
	const float c = far_shell_unit(far_shell_hash(ix, iz + 1, p_salt), 0), d = far_shell_unit(far_shell_hash(ix + 1, iz + 1, p_salt), 0);
	return Math::lerp(Math::lerp(a, b, fx), Math::lerp(c, d, fx), fz);
}

// The far shell's clump field (three value-noise octaves, 7, 19 and 53 m, weights 0.5, 0.3, 0.2, each scaled to
// [-1, 1]) is far from uniform: most of it sits near 0. Its quantile, from a table sampled once, so a threshold at
// 1 - cover leaves the cover's share of the ground under clumps.
float far_shell_clump_quantile(float p_v) {
	struct Table {
		float at[257];
		Table() {
			LocalVector<float> v;
			v.resize(256 * 256);
			const float scales[3] = { 7.0f, 19.0f, 53.0f };
			const float amps[3] = { 0.5f, 0.3f, 0.2f };
			for (int j = 0; j < 256; j++) {
				for (int i = 0; i < 256; i++) {
					float d = 0.0f;
					for (int o = 0; o < 3; o++) {
						d += amps[o] * (far_shell_noise(i * 3.71f + 0.3f, j * 3.71f + 0.7f, scales[o], 0x68E31DA4u + uint32_t(o) * 0x9E3779B9u) - 0.5f) * 2.0f;
					}
					v[j * 256 + i] = d;
				}
			}
			v.sort();
			for (int k = 0; k <= 256; k++) {
				at[k] = v[MIN(k * 256, int(v.size()) - 1)];
			}
		}
	};
	static const Table built; // (the workers' tiles ask for it at the same time)
	const float *table = built.at;
	if (p_v <= table[0]) {
		return 0.0f;
	}
	if (p_v >= table[256]) {
		return 1.0f;
	}
	int lo = 0, hi = 256;
	while (hi - lo > 1) {
		const int mid = (lo + hi) / 2;
		if (table[mid] <= p_v) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	const float span = table[hi] - table[lo];
	return (lo + (span > 0.0f ? (p_v - table[lo]) / span : 0.0f)) / 256.0f;
}

// The distances a level's tiles cover.
void far_shell_band(int p_level, float p_start, float p_end, float &r_lo, float &r_hi) {
	r_lo = p_level > 0 ? MAX(p_start, FAR_SHELL_SPLIT[p_level - 1]) : p_start;
	r_hi = p_level < FAR_SHELL_LEVELS - 1 ? MIN(p_end, FAR_SHELL_SPLIT[p_level]) : p_end;
}
} // namespace

void VegetationField3D::set_far_shell(bool p_on) {
	far_shell = p_on;
	if (!far_shell) {
		_free_far_shell();
	}
}

void VegetationField3D::set_far_shell_clumps(bool p_enabled) {
	if (far_shell_clumps != p_enabled) {
		far_shell_clumps = p_enabled;
		_free_far_shell(); // Rebuilt on the next update.
	}
}

void VegetationField3D::_drop_far_shell_jobs() {
	for (FarShellJob *job : far_shell_jobs) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		memdelete(job);
	}
	far_shell_jobs.clear();
}

void VegetationField3D::_free_far_shell() {
	_drop_far_shell_jobs();
	for (KeyValue<Vector3i, FarShellTile> &kv : far_shell_tiles) {
		if (kv.value.mi) {
			if (kv.value.mi->get_parent()) {
				kv.value.mi->get_parent()->remove_child(kv.value.mi);
			}
			memdelete(kv.value.mi);
		}
	}
	far_shell_tiles.clear();
	far_shell_columns = 0;
}

// A surface's arrays: the caller's CPU copy where it has one, else read back from the rendering server. A read back
// (RenderingServer.mesh_get_surface) maps each of the surface's GPU buffers after flushing and waiting for every frame
// in flight: a valley's Cover made about 35 of them while loading (valley CPU trace, 13 Dec). The engine keeps no CPU
// copy of a mesh (as Unreal's Allow CPU Access or Unity's Read/Write Enabled would), so the numbers the field reads
// from its plants are worked out where the arrays still are (prime_mesh_stats) and travel with the mesh as metadata,
// through the world cache too.
Array VegetationField3D::_surface_arrays(const Ref<Mesh> &p_mesh, int p_surface, const TypedArray<Array> *p_arrays) {
	if (p_arrays && p_surface < p_arrays->size()) {
		return (*p_arrays)[p_surface];
	}
	if (OS::get_singleton()->is_stdout_verbose()) {
		print_line(vformat("VegetationField3D: read back surface %d of %s (%s).", p_surface, p_mesh->get_name(), p_mesh->get_path()));
	}
	return p_mesh->surface_get_arrays(p_surface);
}

void VegetationField3D::prime_mesh_stats(const Ref<Mesh> &p_mesh, const TypedArray<Array> &p_surface_arrays) {
	if (p_mesh.is_null()) {
		return;
	}
	const bool given = p_surface_arrays.size() >= p_mesh->get_surface_count();
	TypedArray<Array> read; // Once for the three, not once each. (A tree with instanced parts is laid out flat for two.)
	const Ref<ArrayMesh> array_mesh = p_mesh;
	if (!given && !p_mesh->has_meta(SNAME("_vegetation_foot_radius")) && (array_mesh.is_null() || array_mesh->get_parts().is_empty())) {
		for (int si = 0; si < p_mesh->get_surface_count(); si++) {
			read.push_back(_surface_arrays(p_mesh, si, nullptr));
		}
	}
	const TypedArray<Array> *arrays = given ? &p_surface_arrays : (read.is_empty() ? nullptr : &read);
	_mesh_albedo(p_mesh, arrays);
	_crown_base(p_mesh, arrays);
	_foot_radius(p_mesh, 1e9f, arrays);
	if (given && !p_mesh->has_meta(SNAME("plant_sway_front"))) {
		PlantGenerator::prime_sway(p_mesh, arrays);
	}
}

// An image's mean colour (linear) over its opaque texels (alpha at least 0.5), sampled on a 64 x 64 grid; alpha 0
// where it has none (or no image).
Color VegetationField3D::_image_opaque_mean(const Ref<Image> &p_image) {
	if (p_image.is_null() || p_image->is_empty()) {
		return Color(0, 0, 0, 0);
	}
	Ref<Image> img = p_image->duplicate();
	if (img->is_compressed()) {
		img->decompress();
	}
	img->convert(Image::FORMAT_RGBA8);
	const int step = MAX(1, MAX(img->get_width(), img->get_height()) / 64);
	double tr = 0.0, tg = 0.0, tb = 0.0, tw = 0.0;
	for (int y = 0; y < img->get_height(); y += step) {
		for (int x = 0; x < img->get_width(); x += step) {
			const Color px = img->get_pixel(x, y);
			if (px.a < 0.5f) {
				continue;
			}
			const Color l = px.srgb_to_linear();
			tr += l.r;
			tg += l.g;
			tb += l.b;
			tw += 1.0;
		}
	}
	if (tw <= 0.0) {
		return Color(0, 0, 0, 0);
	}
	return Color(tr / tw, tg / tw, tb / tw, 1.0f);
}

// What a texture is, for the albedo memo's key, the same in every launch: its content key where it was made
// (prime_texture_stats), else its file. Not a built-in texture's path: a set loaded from the world cache holds its
// textures under a temporary file of that launch ("berlenga_plant_set_<pid>_..res::ImageTexture_x"), so a key on it
// never matched and every textured plant was read back again at each warm launch (valley log, 14 Dec). Else (a
// texture made elsewhere, unsaved) the object itself, for this launch.
uint32_t VegetationField3D::_texture_look(const Ref<Texture2D> &p_texture) {
	static const StringName key = SNAME("_vegetation_texture_key");
	if (p_texture->has_meta(key)) {
		return uint32_t(int64_t(p_texture->get_meta(key)));
	}
	const String path = p_texture->get_path();
	if (path.is_resource_file()) {
		return path.hash();
	}
	return hash_murmur3_one_64(uint64_t(p_texture->get_instance_id()));
}

void VegetationField3D::prime_texture_stats(const Ref<Texture2D> &p_texture, const Ref<Image> &p_image) {
	if (p_texture.is_null() || p_image.is_null() || p_image->is_empty()) {
		return;
	}
	const Vector<uint8_t> data = p_image->get_data();
	uint32_t h = hash_murmur3_buffer(data.ptr(), data.size());
	h = hash_murmur3_one_32(uint32_t(p_image->get_format()), h);
	h = hash_murmur3_one_32(uint32_t(p_image->get_width()) * 65536u + uint32_t(p_image->get_height()), h);
	p_texture->set_meta(SNAME("_vegetation_texture_key"), int64_t(h));
	p_texture->set_meta(SNAME("_vegetation_texture_mean"), _image_opaque_mean(p_image));
}

// A plant mesh's mean albedo as the plant shader draws it (linear): base_color times the vertex colour, the worn
// share (vertex alpha) yellowed and browned as the shader does, by triangle area over every surface. The far shell's
// colour, so the far stand has the near plants' own hue (a dry sward's gold, not its leaves' green).
Color VegetationField3D::_mesh_albedo(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays) {
	if (p_mesh.is_null()) {
		return Color(0, 0, 0, 0);
	}
	// Kept with what it was worked out from on the materials side (each surface's colour parameters and texture), so
	// a material changed after the mesh was grown is read again rather than drawn with a stale colour.
	uint32_t looks = hash_murmur3_one_32(p_mesh->get_surface_count());
	for (int si = 0; si < p_mesh->get_surface_count(); si++) {
		const Ref<ShaderMaterial> sm = p_mesh->surface_get_material(si);
		if (sm.is_null()) {
			looks = hash_murmur3_one_32(0, looks);
			continue;
		}
		looks = hash_murmur3_one_32(sm->get_shader_parameter(SNAME("base_color")).hash(), looks);
		looks = hash_murmur3_one_32(sm->get_shader_parameter(SNAME("dead_color")).hash(), looks);
		const Ref<Texture2D> tex = sm->get_shader_parameter(SNAME("albedo_tex"));
		if (tex.is_valid()) {
			looks = hash_murmur3_one_32(_texture_look(tex), looks);
			looks = hash_murmur3_one_32(tex->get_width() * 65536 + tex->get_height(), looks);
		}
	}
	static const StringName key = SNAME("_vegetation_albedo"), key_looks = SNAME("_vegetation_albedo_looks");
	if (p_mesh->has_meta(key) && int64_t(p_mesh->get_meta(key_looks, -1)) == int64_t(looks)) {
		return p_mesh->get_meta(key);
	}
	const Color albedo = _mesh_albedo_of(p_mesh, p_arrays);
	p_mesh->set_meta(key, albedo);
	p_mesh->set_meta(key_looks, int64_t(looks));
	return albedo;
}

// A mesh with instanced parts (a tree's shoots, ArrayMesh.parts) and no arrays given is read laid out flat: each part's
// first 4096 records (a fair sample, shoot records being stored in random order) grown to keep the leaf area. The flat
// mesh's arrays come with it (r_arrays): reading them back from the rendering server cost a GPU wait per surface, about
// 200 in a cold bamboo grove launch (16 Dec).
static Ref<Mesh> _parts_flat(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays, TypedArray<Array> &r_arrays) {
	const Ref<ArrayMesh> am = p_mesh;
	if (p_arrays || am.is_null() || am->get_parts().is_empty()) {
		return Ref<Mesh>();
	}
	return PlantGenerator::flatten_parts_sampled(p_mesh, 4096, &r_arrays);
}

Color VegetationField3D::_mesh_albedo_of(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays) {
	TypedArray<Array> flat_arrays;
	const Ref<Mesh> flat = _parts_flat(p_mesh, p_arrays, flat_arrays);
	if (flat.is_valid() && flat != p_mesh) {
		return _mesh_albedo_of(flat, &flat_arrays);
	}
	double r = 0.0, g = 0.0, b = 0.0, area = 0.0;
	for (int si = 0; si < p_mesh->get_surface_count(); si++) {
		if (p_mesh->surface_get_primitive_type(si) != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const Array arr = _surface_arrays(p_mesh, si, p_arrays);
		const PackedVector3Array v = arr[Mesh::ARRAY_VERTEX];
		PackedColorArray c = arr[Mesh::ARRAY_COLOR];
		if (p_arrays) {
			// The mesh holds its colours as RGBA8 (RenderingServer's vertex format), and a read-back returns those
			// bytes: the CPU copy is rounded the same way, so both give the colour that is drawn, to the bit.
			Color *cw = c.ptrw();
			for (int i = 0; i < c.size(); i++) {
				for (int k = 0; k < 4; k++) {
					cw[i].components[k] = uint8_t(CLAMP(cw[i].components[k] * 255.0, 0.0, 255.0)) / 255.0;
				}
			}
		}
		const PackedInt32Array ix = arr[Mesh::ARRAY_INDEX];
		Color base(1, 1, 1), dead_c(0.36f, 0.24f, 0.11f);
		const Ref<ShaderMaterial> sm = p_mesh->surface_get_material(si);
		if (sm.is_valid() && sm->get_shader_parameter(SNAME("albedo_tex")).get_type() == Variant::OBJECT) {
			// Textured cards: their colour is the texture's (its mean, where opaque), white without it.
			// Kept with the texture where it was made (prime_texture_stats), else read back (Texture2D.get_image).
			const Ref<Texture2D> tex = sm->get_shader_parameter(SNAME("albedo_tex"));
			static const StringName mean_key = SNAME("_vegetation_texture_mean");
			Color mean(0, 0, 0, 0);
			if (tex.is_valid() && tex->has_meta(mean_key)) {
				mean = tex->get_meta(mean_key);
			} else if (tex.is_valid()) {
				if (OS::get_singleton()->is_stdout_verbose()) {
					print_line(vformat("VegetationField3D: read back texture %s (%s).", tex->get_name(), tex->get_path()));
				}
				mean = _image_opaque_mean(tex->get_image());
			}
			if (mean.a <= 0.0f) {
				return Color(0, 0, 0, 0); // Unknown: the far colour stands.
			}
			base = Color(mean.r, mean.g, mean.b);
		} else if (sm.is_valid()) {
			const Variant bc = sm->get_shader_parameter(SNAME("base_color"));
			if (bc.get_type() == Variant::COLOR) {
				base = Color(bc).srgb_to_linear();
			}
			const Variant dc = sm->get_shader_parameter(SNAME("dead_color"));
			if (dc.get_type() == Variant::COLOR) {
				dead_c = Color(dc).srgb_to_linear();
			}
		}
		const int tris = ix.is_empty() ? v.size() / 3 : ix.size() / 3;
		for (int t = 0; t < tris; t++) {
			const int i0 = ix.is_empty() ? t * 3 : ix[t * 3], i1 = ix.is_empty() ? t * 3 + 1 : ix[t * 3 + 1], i2 = ix.is_empty() ? t * 3 + 2 : ix[t * 3 + 2];
			const float a = 0.5f * (v[i1] - v[i0]).cross(v[i2] - v[i0]).length();
			if (a <= 0.0f) {
				continue;
			}
			Color vc = c.size() == v.size() ? (c[i0] + c[i1] + c[i2]) / 3.0f : Color(1, 1, 1, 1);
			Color al(base.r * vc.r, base.g * vc.g, base.b * vc.b);
			const float dead = 1.0f - vc.a;
			if (dead > 0.0f) {
				const float luma = al.r * 0.2126f + al.g * 0.7152f + al.b * 0.0722f;
				const float ky = CLAMP(luma * 8.0f, 0.6f, 1.4f), kb = CLAMP(luma * 6.0f, 0.55f, 1.5f);
				const Color yellow(0.30f * ky, 0.20f * ky, 0.025f * ky);
				const Color brown(dead_c.r * kb, dead_c.g * kb, dead_c.b * kb);
				const Color worn = yellow.lerp(brown, Math::smoothstep(0.35f, 0.85f, dead));
				al = al.lerp(worn, Math::smoothstep(0.0f, 0.5f, dead));
			}
			r += al.r * a;
			g += al.g * a;
			b += al.b * a;
			area += a;
		}
	}
	if (area <= 0.0) {
		return Color(0, 0, 0, 0);
	}
	return Color(r / area, g / area, b / area, 1.0f);
}

// Where the shell starts: inside the streamed plants' thinning, so it rises under them.
float VegetationField3D::_far_shell_start() const {
	float reach = 0.0f;
	for (const PlaceSpecies &ps : stream_setup.species) {
		if (ps.sp.is_valid()) {
			// An unranged species is drawn as far as the field streams.
			reach = MAX(reach, ps.range > 0.0f ? MAX(ps.reach, ps.range) : stream_radius);
		}
	}
	const float streamed = MIN(stream_radius, reach > 0.0f ? reach : stream_radius);
	return MAX(streamed * 0.6f, 4.0f);
}

// Returns true while tiles are still to build.
bool VegetationField3D::_update_far_shell(const Vector2 &p_centre, uint64_t p_t0, uint64_t p_budget) {
	if (!far_shell || !stream_setup_valid || !stream_setup.map) {
		if (!far_shell_tiles.is_empty() || !far_shell_jobs.is_empty()) {
			_free_far_shell();
		}
		return false;
	}
	const float start = _far_shell_start();
	const float end = far_shell_range;
	if (end <= start) {
		if (!far_shell_tiles.is_empty() || !far_shell_jobs.is_empty()) {
			_free_far_shell();
		}
		return false;
	}
	// Tiles back from the workers, the old one of each shown until now.
	far_shell_clock++;
	for (uint32_t i = 0; i < far_shell_jobs.size();) {
		FarShellJob *job = far_shell_jobs[i];
		// Behind busy workers a tile comes when it is ready, the old one shown until then.
		if (job->due > far_shell_clock || (job->due + FAR_SHELL_LATE > far_shell_clock && !WorkerThreadPool::get_singleton()->is_task_completed(job->task))) {
			i++;
			continue;
		}
		if (OS::get_singleton()->get_ticks_usec() - p_t0 > p_budget) {
			break;
		}
		perf_feature_add(PERF_FAR_SHELL_TILES, 1);
		perf_feature_add(PERF_FAR_SHELL_TILES_WORKER, 1);
		perf_feature_add(PERF_FAR_SHELL_TILES_WAITED, !WorkerThreadPool::get_singleton()->is_task_completed(job->task));
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		_far_shell_commit(*job);
		memdelete(job);
		far_shell_jobs.remove_at(i);
	}
	struct Want {
		Vector3i key;
		float d;
		bool operator<(const Want &o) const { return d < o.d; }
	};
	LocalVector<Want> want;
	HashSet<Vector3i> wanted;
	float size = FAR_SHELL_TILE;
	for (int level = 0; level < FAR_SHELL_LEVELS; level++, size *= 4.0f) {
		const float cell = size / FAR_SHELL_CELLS;
		float lo_d, hi_d;
		far_shell_band(level, start, end, lo_d, hi_d);
		if (hi_d <= lo_d) {
			continue;
		}
		const Vector2i lo(int(Math::floor((p_centre.x - hi_d) / size)), int(Math::floor((p_centre.y - hi_d) / size)));
		const Vector2i hi(int(Math::floor((p_centre.x + hi_d) / size)), int(Math::floor((p_centre.y + hi_d) / size)));
		for (int z = lo.y; z <= hi.y; z++) {
			for (int x = lo.x; x <= hi.x; x++) {
				const Vector2 p0(x * size, z * size);
				const Vector2 nearest(CLAMP(p_centre.x, p0.x, p0.x + size), CLAMP(p_centre.y, p0.y, p0.y + size));
				const float d_near = nearest.distance_to(p_centre);
				const float d_far = Vector2(MAX(Math::abs(p_centre.x - p0.x), Math::abs(p_centre.x - p0.x - size)), MAX(Math::abs(p_centre.y - p0.y), Math::abs(p_centre.y - p0.y - size))).length();
				if (d_near > hi_d || d_far < lo_d || !stream_setup.rect.intersects(Rect2(p0, Vector2(size, size)))) {
					continue;
				}
				const Vector3i k(x, z, level);
				wanted.insert(k);
				const FarShellTile *have = far_shell_tiles.getptr(k);
				// Holding an edge (or the inner rise): built again once the centre has moved a cell.
				const bool edge = d_near < lo_d + start * 0.5f + cell || d_far > hi_d;
				if (!have || (edge && have->built_at.distance_to(p_centre) > cell)) {
					want.push_back({ k, d_near });
				}
			}
		}
	}
	// As the camera moves, every tile that holds the inner edge is built again each cell of the way: on workers, a few
	// at a time, nearest first. The first ones are built at once, with the field.
	const bool first = far_shell_tiles.is_empty() && far_shell_jobs.is_empty();
	want.sort();
	bool busy = false;
	LocalVector<FarShellKind> kinds;
	for (const Want &w : want) {
		bool under_way = false;
		for (const FarShellJob *job : far_shell_jobs) {
			under_way = under_way || job->key == w.key;
		}
		if (under_way) {
			continue;
		}
		if (far_shell_jobs.size() >= FAR_SHELL_JOBS) {
			busy = true;
			break;
		}
		if (kinds.is_empty()) {
			_far_shell_kinds(kinds);
		}
		FarShellJob *job = memnew(FarShellJob);
		job->key = w.key;
		job->centre = p_centre;
		job->start = start;
		job->range = far_shell_range;
		job->clumps = far_shell_clumps;
		job->kinds = kinds;
		job->map = stream_setup.map;
		job->rect = stream_setup.rect;
		job->ground_y = get_global_position().y;
		job->to_local = get_global_transform().affine_inverse();
		if (first) {
			_far_shell_build(job);
			_far_shell_commit(*job);
			perf_feature_add(PERF_FAR_SHELL_TILES, 1);
			memdelete(job);
		} else {
			job->due = far_shell_clock + FAR_SHELL_DUE;
			// High priority: behind the long background work it would come late, and the frame would wait.
			job->task = WorkerThreadPool::get_singleton()->add_native_task(&VegetationField3D::_far_shell_build, job, true, "VegetationField3D far shell");
			far_shell_jobs.push_back(job);
		}
	}
	busy = busy || !far_shell_jobs.is_empty();
	LocalVector<Vector3i> drop;
	for (const KeyValue<Vector3i, FarShellTile> &kv : far_shell_tiles) {
		if (!wanted.has(kv.key)) {
			drop.push_back(kv.key);
		}
	}
	for (const Vector3i &k : drop) {
		FarShellTile &t = far_shell_tiles[k];
		far_shell_columns -= t.columns;
		if (t.mi) {
			remove_child(t.mi);
			memdelete(t.mi);
		}
		far_shell_tiles.erase(k);
	}
	return busy;
}

// The kinds of plant the far shell stands for, the same for all its tiles.
void VegetationField3D::_far_shell_kinds(LocalVector<FarShellKind> &r_kinds) const {
	for (const PlaceSpecies &ps : stream_setup.species) {
		// Unranged species too: they end where the field stops streaming (a heath's gorse and heather would leave the
		// ground bare past the stream radius otherwise).
		if (ps.sp.is_null() || ps.far_color.a <= 0.0f || ps.meshes.is_empty() || ps.meshes[0].is_null() || ps.nebkha_slot >= 0) {
			continue;
		}
		const PlantSpecies *sp = ps.sp.ptr();
		if (sp->get_rule_range(PlantSpecies::RULE_SHADE).x > 0.0f || sp->uses_dune() || sp->uses_coast() || sp->uses_spring() || sp->uses_pool() || sp->uses_water_table() || ps.deadwood_reach > 0.0f || _context_only(sp)) {
			continue;
		}
		// A species whose own far form takes over past its plants (meta "far_shell" false: the trees module's crown
		// hulls and skyline trees) stays out of the shell.
		// Trees (a crown that shades the field, or a far tail of their own, meta far_widen) never: their own far forms
		// carry them (drawn tails, crown hulls, skyline trees), and the shell drew their mass from their habitat rules
		// alone, without the stand's patches, clearings or extent, as olive mounds metres tall over open hillsides
		// (landscape valley, 23 Nov: a 60 m forest raised a "forest" of shell over every slope to the skyline).
		if (!bool(sp->get_meta(SNAME("far_shell"), true)) || sp->get_canopy_radius() > 0.0f || bool(sp->get_meta(SNAME("far_widen"), false))) {
			continue;
		}
		const Vector2 sr = sp->get_scale_range();
		const float h = _rest_aabb(ps.meshes[0]).get_end().y * 0.5f * (sr.x + sr.y);
		// The share of ground its leaves hide where it grows at full suitability: its plants a square metre (a Poisson
		// disc pattern of its spacing holds about 0.7 / spacing^2, times its density), each a disc of its crown's
		// half width at its mean scale, half of it leaves, overlapping at random (1 - e^-x).
		const AABB ab = _rest_aabb(ps.meshes[0]);
		const float r = 0.25f * (ab.size.x + ab.size.z) * 0.5f * (sr.x + sr.y);
		const float per_m2 = 0.7f * sp->get_density() / MAX(sp->get_spacing() * sp->get_spacing(), 1e-4f);
		const float cover = 1.0f - Math::exp(-per_m2 * Math::PI * r * r * 0.5f) * 1.0f;
		if (h < 0.5f || cover <= 0.01f) {
			// Low herbs and grasses: the sward's own far blades and columns (GrassField3D) and the ground's far colour
			// carry them; a layer here would stand over the far blades and hide them.
			continue;
		}
		// The plant's own drawn hue when known (its far colour is its leaves' only: a dry sward is gold, not green),
		// no brighter than a little over its far colour: white umbels or petals are a small share of a plant seen
		// from afar, under and between its leaves.
		Color tone = ps.far_color;
		if (ps.far_albedo.a > 0.0f) {
			const float lf = ps.far_color.get_luminance();
			const float la = MAX(ps.far_albedo.get_luminance(), 1e-4f);
			const float k = MIN(la, 1.3f * lf) / la;
			tone = Color(ps.far_albedo.r * k, ps.far_albedo.g * k, ps.far_albedo.b * k, 1.0f);
		}
		r_kinds.push_back({ ps.sp, h, tone, cover, ps.range > 0.0f ? ps.range : stream_radius });
		if (OS::get_singleton()->get_environment("VEG_FAR_SHELL_DEBUG") == "1") {
			print_line(vformat("far shell kind h %.2f cover %.2f spacing %.2f density %.2f", h, cover, sp->get_spacing(), sp->get_density()));
		}
	}
}

// One tile of the far shell. Each cell reads every ranged species' cover there: its suitability (with its patches)
// times its density times the ground it hides (far_color alpha). The cell's canopy is their expected height (each
// species' mesh at its mean scale, by its cover), varied by a hash so the stand is lumpy, and their mean far colour
// by cover; the surface's corners take the mean of the cells round them, so it is one draped layer that thins down
// into the ground where the cover thins, with no boxes (the "canopy height model" of remote sensing, and the far
// grass shell's idea). It rises out of the ground over a band inside the streamed plants' thinning. Species that
// need the crowns' shade, sand, a coast or pools are left out: their rules cannot be read this far out.
// On a worker, from the job alone: the map and the species are held as a placed tile's job holds them.
void VegetationField3D::_far_shell_build(void *p_job) {
	FarShellJob *job = static_cast<FarShellJob *>(p_job);
	if (job->kinds.is_empty()) {
		return;
	}
	const int level = job->key.z;
	float size = FAR_SHELL_TILE;
	for (int l = 0; l < level; l++) {
		size *= 4.0f;
	}
	const float cell = size / FAR_SHELL_CELLS;
	float lo_d, hi_d;
	far_shell_band(level, job->start, job->range, lo_d, hi_d);
	const float rise = job->start * 0.5f; // The band it rises out of the ground over, past job->start.
	const int bx = job->key.x * FAR_SHELL_CELLS;
	const int bz = job->key.y * FAR_SHELL_CELLS;
	const int n = FAR_SHELL_CELLS + 2;
	const float gy = job->ground_y;
	const TerrainDataMap3D *map = job->map;
	const uint32_t salt = 0x7F4A7C15u;
	// Cells with a ring of neighbours, so the tiles' edges agree.
	LocalVector<float> hgt;
	LocalVector<Color> col;
	LocalVector<float> fill; // the stand's share of the cell's ground at the clumps' scale (1 off the clumps' edges)
	hgt.resize(n * n);
	col.resize(n * n);
	fill.resize(n * n);
	for (int j = 0; j < n; j++) {
		for (int i = 0; i < n; i++) {
			const int cx = bx + i - 1, cz = bz + j - 1;
			const Vector2 q((cx + 0.5f) * cell, (cz + 0.5f) * cell);
			hgt[j * n + i] = 0.0f;
			col[j * n + i] = Color(0, 0, 0, 0);
			fill[j * n + i] = 0.0f;
			if (!job->rect.has_point(q)) {
				continue;
			}
			const Vector3 at(q.x, gy, q.y);
			float none = 1.0f;
			float sum = 0.0f;
			float hs = 0.0f;
			Color cs(0, 0, 0, 0);
			const float dq = q.distance_to(job->centre);
			for (const FarShellKind &k : job->kinds) {
				// Each kind takes over from its own plants only where they end (the last 15% of their range): inside
				// it the solid shell showed between airy plants as a flat wall of peaks (landscape meadow view, 23 Nov,
				// a 2.3 m tall grass drawn to 60 m under a shell from 48 m).
				const float handover = Math::smoothstep(0.85f * k.reach, k.reach, dq);
				const float c = handover > 0.0f ? k.cover * handover * CLAMP(k.sp->get_suitability(map, at), 0.0f, 1.0f) : 0.0f;
				if (c <= 0.0f) {
					continue;
				}
				sum += c;
				hs += c * k.height;
				cs += k.color * c;
				none *= 1.0f - c;
			}
			if (sum <= 0.0f) {
				continue;
			}
			const float cover = 1.0f - none;
			const uint32_t h = far_shell_hash(cx, cz, salt ^ uint32_t(level));
			// Expected height where it grows, by the cover; clumped by the hash (more variation where it is thin).
			const float lump = 1.0f + (far_shell_unit(h, 0) - 0.5f) * (0.5f + 0.6f * (1.0f - cover));
			// Clumps and gaps (docs/ideas/vegetation.md, "Next round", 3): heath, gorse and scrub stand in clumps with
			// open ground between, which is what keeps a far hillside's grain (the canopy height models of remote
			// sensing show the same). Where the cells are fine enough to hold them, the stand stands at its full mass
			// where a clump field (three octaves, 7, 19 and 53 m) is over its cover's threshold and opens to the ground
			// elsewhere, so about its cover's share of the ground is under clumps; each octave fades out as the cells
			// grow past about a third of its size (prefiltered, as a mip), leaving the even mass by cover.
			float dev = 0.0f, act = 0.0f;
			const float scales[3] = { 7.0f, 19.0f, 53.0f };
			const float amps[3] = { 0.5f, 0.3f, 0.2f };
			for (int o = 0; o < (job->clumps ? 3 : 0); o++) {
				const float a = 1.0f - Math::smoothstep(0.35f, 0.6f, cell / scales[o]);
				if (a > 0.0f) {
					dev += a * amps[o] * (far_shell_noise(q.x, q.y, scales[o], 0x68E31DA4u + uint32_t(o) * 0x9E3779B9u) - 0.5f) * 2.0f;
					act += a * amps[o];
				}
			}
			float mass = cover;
			float fl = 1.0f;
			if (act > 0.0f) {
				// The field's own distribution (far_shell_clump_quantile()) turns it uniform, so a threshold at 1 - cover
				// puts the clumps on the cover's share of the ground. Its band is the clump's margin, where the stand thins
				// out to the open ground (a tenth of the field's range each side; at 0.06 the clumps ended in a cut).
				const float u = far_shell_clump_quantile(dev / act);
				const float open = Math::smoothstep(1.0f - cover - 0.1f, 1.0f - cover + 0.1f, u);
				mass = Math::lerp(cover, open, act);
				fl = Math::lerp(1.0f, open, act);
			}
			// Its mass, not its tips: the stand's tops are mostly air, and a sward's own blades (GrassField3D's far
			// rings and columns) stand through it.
			hgt[j * n + i] = 0.4f * hs / sum * mass * lump;
			col[j * n + i] = Color(cs.r / sum, cs.g / sum, cs.b / sum, cover);
			fill[j * n + i] = fl;
		}
	}
	// Corners: the mean of the cells round them, on the ground (jittered by a hash shared with the neighbours).
	float hc_top = 0.0f; // The tallest stand's full mass, for the clumps' shade.
	for (const FarShellKind &k : job->kinds) {
		hc_top = MAX(hc_top, 0.4f * k.height);
	}
	const int m = FAR_SHELL_CELLS + 1;
	LocalVector<Vector3> corner;
	LocalVector<float> ch;
	LocalVector<Color> cc;
	LocalVector<float> cf;
	corner.resize(m * m);
	ch.resize(m * m);
	cc.resize(m * m);
	cf.resize(m * m);
	for (int j = 0; j < m; j++) {
		for (int i = 0; i < m; i++) {
			const uint32_t h = far_shell_hash(bx + i, bz + j, salt ^ 0x85EBCA6Bu ^ uint32_t(level));
			const float x = (bx + i + (far_shell_unit(h, 0) - 0.5f) * 0.5f) * cell;
			const float z = (bz + j + (far_shell_unit(h, 16) - 0.5f) * 0.5f) * cell;
			float hh = 0.0f;
			float ff = 0.0f;
			Color c(0, 0, 0, 0);
			float w = 0.0f;
			for (int dj = 0; dj < 2; dj++) {
				for (int di = 0; di < 2; di++) {
					const int k = (j + dj) * n + i + di;
					hh += hgt[k];
					ff += fill[k];
					if (col[k].a > 0.0f) {
						c += Color(col[k].r, col[k].g, col[k].b, 1.0f) * col[k].a;
						w += col[k].a;
					}
				}
			}
			const float d = Vector2(x, z).distance_to(job->centre);
			const float up = rise > 0.0f ? CLAMP((d - job->start) / rise, 0.0f, 1.0f) : 1.0f;
			ch[j * m + i] = 0.25f * hh * up * up * (3.0f - 2.0f * up);
			cf[j * m + i] = 0.25f * ff;
			cc[j * m + i] = w > 0.0f ? Color(c.r / w, c.g / w, c.b / w, CLAMP(w * 0.25f, 0.0f, 1.0f)) : Color(0, 0, 0, 0);
			corner[j * m + i] = Vector3(x, map->get_height_at(Vector3(x, gy, z)), z);
		}
	}
	// The ground the shell rides on is finer than its cells (8 m at the second level, 32 m at the third): drawn
	// between its corners as flat triangles, it cut through every rise inside a cell, and the ground showed through
	// the stand in strips along the contours of low hummocks past the first level's end (home loop, 4 Dec). Each
	// corner is lifted by the most the ground rises above the shell's own triangles over the cells round it, the
	// bound ROAM keeps between a coarse surface and the fine one under it (its "wedgie" thickness: Duchaineau et al.
	// 1997, "ROAMing terrain", IEEE Visualization; the same conservative bound as maximum mipmaps, Tevs, Ihrke and
	// Seidel 2008, I3D). A plane slope lifts nothing; only relief inside a cell does. The ground is sampled every
	// 2 m or so (the data map's own grain), the triangles as drawn (split along corner 0 to 2), and the lift is held
	// to the stand's own height at the corner (below).
	LocalVector<float> lift;
	lift.resize(m * m);
	for (int k = 0; k < m * m; k++) {
		lift[k] = 0.0f;
	}
	{
		const int sub = CLAMP(int(Math::ceil(cell / 2.0f)), 1, 8);
		for (int j = 0; j < (sub >= 2 ? FAR_SHELL_CELLS : 0); j++) {
			for (int i = 0; i < FAR_SHELL_CELLS; i++) {
				const int k[4] = { j * m + i, j * m + i + 1, (j + 1) * m + i + 1, (j + 1) * m + i };
				float rise_max = 0.0f;
				for (int b = 0; b <= sub; b++) {
					for (int a = 0; a <= sub; a++) {
						if ((a == 0 || a == sub) && (b == 0 || b == sub)) {
							continue; // the corners themselves
						}
						const float s = float(a) / sub, t = float(b) / sub;
						// Barycentric on the triangle the point falls in: (0, 1, 2) for s >= t, (0, 2, 3) otherwise.
						const Vector3 p = s >= t ? corner[k[0]] + (corner[k[1]] - corner[k[0]]) * (s - t) + (corner[k[2]] - corner[k[0]]) * t : corner[k[0]] + (corner[k[3]] - corner[k[0]]) * (t - s) + (corner[k[2]] - corner[k[0]]) * s;
						const float g = map->get_height_at(Vector3(p.x, gy, p.z));
						rise_max = MAX(rise_max, g - p.y);
					}
				}
				for (int c = 0; c < 4; c++) {
					lift[k[c]] = MAX(lift[k[c]], rise_max);
				}
			}
		}
		// At most the stand's own height there: past it (a steep convex foot under a wall, a cell's rise of metres)
		// the shell would float over the ground as a smooth sheet, hiding the rock and scree it stands in front of,
		// and the stand is that thin over a rise anyway. A corner with no stand is not lifted.
		for (int k = 0; k < m * m; k++) {
			corner[k].y += MIN(lift[k], MAX(ch[k], 0.0f));
		}
	}
	PackedVector3Array &verts = job->verts;
	PackedVector3Array &normals = job->normals;
	PackedColorArray &colors = job->colors;
	PackedInt32Array &idx = job->indices;
	const Transform3D &to_local = job->to_local;
	// One vertex a corner (shared), normals from the surface's slope.
	LocalVector<int> vid;
	vid.resize(m * m);
	const float lift_min = 0.03f; // Under this the corner is ground: the surface sinks a little into it there.
	for (int j = 0; j < m; j++) {
		for (int i = 0; i < m; i++) {
			vid[j * m + i] = -1;
		}
	}
	for (int j = 0; j < FAR_SHELL_CELLS; j++) {
		for (int i = 0; i < FAR_SHELL_CELLS; i++) {
			const int k[4] = { j * m + i, j * m + i + 1, (j + 1) * m + i + 1, (j + 1) * m + i };
			float top = 0.0f;
			for (int c = 0; c < 4; c++) {
				top = MAX(top, ch[k[c]]);
			}
			// Each cell kept stands inside the band and has some cover above the ground.
			const Vector2 mid = (Vector2(corner[k[0]].x, corner[k[0]].z) + Vector2(corner[k[2]].x, corner[k[2]].z)) * 0.5f;
			const float dm = mid.distance_to(job->centre);
			if (top < lift_min || dm < lo_d || dm >= hi_d) {
				continue;
			}
			job->columns++;
			for (int c = 0; c < 4; c++) {
				if (vid[k[c]] >= 0) {
					continue;
				}
				const int ci = k[c] % m, cj = k[c] / m;
				// The surface's slope from the neighbouring corners.
				const int il = MAX(ci - 1, 0), ir = MIN(ci + 1, m - 1), jl = MAX(cj - 1, 0), jr = MIN(cj + 1, m - 1);
				const Vector3 pl = corner[cj * m + il] + Vector3(0, ch[cj * m + il], 0);
				const Vector3 pr = corner[cj * m + ir] + Vector3(0, ch[cj * m + ir], 0);
				const Vector3 pd = corner[jl * m + ci] + Vector3(0, ch[jl * m + ci], 0);
				const Vector3 pu = corner[jr * m + ci] + Vector3(0, ch[jr * m + ci], 0);
				Vector3 nn = (pu - pd).cross(pr - pl).normalized();
				if (nn.y < 0.0f) {
					nn = -nn;
				}
				const float hc = ch[k[c]];
				const Vector3 p = corner[k[c]] + Vector3(0, hc >= lift_min ? hc : -0.05f, 0);
				// Down into the stand where it is low (its own shade), the colour of what grows round it.
				const Color base = cc[k[c]].a > 0.0f ? cc[k[c]] : Color(0.1f, 0.1f, 0.08f, 0.0f);
				// Mottled at the clumps' scale and in larger patches. No further darkening for the shade between tops:
				// the plants' far colour is measured on screen with their own self-shade (docs/ideas/vegetation.md, "Far
				// colour matched to the plants on screen"), and a darker shell read as black blotches next to the
				// plants it continues (dry heath bench, 20 Nov: about half their brightness). The low corners round a
				// clump sit a little in its shade, its tops in light.
				const float mottle = (0.8f + 0.4f * far_shell_noise(corner[k[c]].x, corner[k[c]].z, 3.0f, 0x2545F491u)) * (0.75f + 0.5f * far_shell_noise(corner[k[c]].x, corner[k[c]].z, 23.0f, 0x9E3779B9u));
				const float rel = hc_top > 0.0f ? CLAMP(hc / hc_top, 0.0f, 1.0f) : 1.0f;
				const float shade = mottle * (0.85f + 0.15f * rel);
				vid[k[c]] = verts.size();
				verts.push_back(to_local.xform(p));
				normals.push_back(to_local.basis.xform(nn).normalized());
				// Alpha: the stand's share at the clumps' margin, which the material's hashed alpha test keeps by that share
				// (_far_volume_mat()); 0 at a corner sunk into the ground, so the stand's own edge (where the cover ends,
				// at rock or bare soil) thins out over its last cell instead of cutting along the ground.
				const float a = hc >= lift_min ? CLAMP(cf[k[c]], 0.0f, 1.0f) : 0.0f;
				colors.push_back(Color(base.r * shade, base.g * shade, base.b * shade, a));
			}
			// Godot's front faces wind clockwise seen from the front (up here).
			idx.append_array(PackedInt32Array({ vid[k[0]], vid[k[1]], vid[k[2]], vid[k[0]], vid[k[2]], vid[k[3]] }));
		}
	}
	if (verts.is_empty()) {
		return;
	}
	// Winding check on the first triangle: facing up, or flip all.
	{
		const Vector3 a = verts[idx[0]], b = verts[idx[1]], c = verts[idx[2]];
		if ((b - a).cross(c - a).dot(to_local.basis.xform(Vector3(0, 1, 0))) > 0.0f) {
			for (int t = 0; t < idx.size(); t += 3) {
				const int tmp = idx[t + 1];
				idx.write[t + 1] = idx[t + 2];
				idx.write[t + 2] = tmp;
			}
		}
	}
}

// Puts a built tile on screen in place of the one before it.
void VegetationField3D::_far_shell_commit(const FarShellJob &p_job) {
	FarShellTile tile;
	tile.built_at = p_job.centre;
	tile.columns = p_job.columns;
	if (!p_job.verts.is_empty()) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = p_job.verts;
		arrays[Mesh::ARRAY_NORMAL] = p_job.normals;
		arrays[Mesh::ARRAY_COLOR] = p_job.colors;
		arrays[Mesh::ARRAY_INDEX] = p_job.indices;
		Ref<ArrayMesh> mesh;
		mesh.instantiate();
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		mesh->surface_set_material(0, _far_volume_mat());
		mesh->set_meta(SNAME("far_volume"), true);
		tile.mi = memnew(MeshInstance3D);
		tile.mi->set_mesh(mesh);
		// Under a pixel's shadow this far out; the path tracer traces them anyway.
		tile.mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		tile.mi->set_name(vformat("FarShell_%d_%d_%d", p_job.key.x, p_job.key.y, p_job.key.z));
		add_child(tile.mi, false, INTERNAL_MODE_BACK);
	}
	FarShellTile *have = far_shell_tiles.getptr(p_job.key);
	if (have) {
		far_shell_columns -= have->columns;
		if (have->mi) {
			remove_child(have->mi);
			memdelete(have->mi);
		}
		*have = tile;
	} else {
		far_shell_tiles.insert(p_job.key, tile);
	}
	far_shell_columns += tile.columns;
}

// The maps from placed tiles (canopy, stand shade, forest floor, far colour), computed from the
// tiles' crowns and far colour alone, so streaming runs it on a worker; _apply_maps() hands the
// result to the field and the renderer on the main thread.
void VegetationField3D::_compute_maps(Maps &r_maps, const LocalVector<const LocalVector<Crown> *> &p_crowns, const LocalVector<const LocalVector<FarAdd> *> &p_far) {
	// The crowns as the field's canopy, in a hash grid (get_shade_at()).
	for (const LocalVector<Crown> *list : p_crowns) {
		for (const Crown &c : *list) {
			r_maps.crowns.push_back(c);
			r_maps.grid[Vector2i(int(Math::floor(c.xz.x / CROWN_CELL)), int(Math::floor(c.xz.y / CROWN_CELL)))].push_back(r_maps.crowns.size() - 1);
			r_maps.max_radius = MAX(r_maps.max_radius, c.radius);
		}
	}
	_apply_canopy_losses(r_maps.crowns, r_maps.canopy_losses);
	const float reach = r_maps.max_radius * 1.4f;
	const Rect2 &rect = r_maps.maps_rect;
	if (!r_maps.crowns.is_empty() && rect.has_area()) {
		if (r_maps.want_canopy) {
			// The placed crowns as WeatherMap3D's canopy_map (height in red, leaf area / 4 in
			// green), so snow interception, wind in the stand and anything else reading
			// get_canopy_closure_at() sees the same forest. A crown's opacity is Beer's law with
			// the weather map's extinction of 0.5, opacity = 1 - exp(-0.5 LAI), so
			// LAI = -2 ln(1 - opacity) and overlapping crowns add their leaf area exactly as
			// get_shade_at() multiplies their transmission: closure there equals this shade.
			const int w = CLAMP(int(Math::ceil(rect.size.x)), 1, 1024); // About 1 m cells.
			const int h = CLAMP(int(Math::ceil(rect.size.y)), 1, 1024);
			r_maps.canopy = Image::create_empty(w, h, false, Image::FORMAT_RGF);
			const int r = int(Math::ceil(reach / CROWN_CELL));
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					const Vector2 p = rect.position + Vector2((x + 0.5f) * rect.size.x / w, (y + 0.5f) * rect.size.y / h);
					const Vector2i gc(int(Math::floor(p.x / CROWN_CELL)), int(Math::floor(p.y / CROWN_CELL)));
					float lai = 0.0f;
					float top = 0.0f;
					float best = 0.0f;
					for (int dz = -r; dz <= r; dz++) {
						for (int dx = -r; dx <= r; dx++) {
							const LocalVector<int> *bucket = r_maps.grid.getptr(gc + Vector2i(dx, dz));
							if (!bucket) {
								continue;
							}
							for (int idx : *bucket) {
								const Crown &c = r_maps.crowns[idx];
								const float d = c.xz.distance_to(p) / c.radius;
								if (d >= 1.4f) {
									continue;
								}
								// The same crown term as _shade_at(), as leaf area.
								const float o = MIN(c.opacity * (1.0f - Math::smoothstep(0.6f, 1.4f, d)), 0.999f);
								const float l = -2.0f * Math::log(1.0f - o);
								lai += l;
								if (l > best) {
									best = l;
									top = c.top;
								}
							}
						}
					}
					r_maps.canopy->set_pixel(x, y, Color(lai > 0.0f ? MAX(top, 0.1f) : 0.0f, lai * 0.25f, 0.0f));
				}
			}
		}

		// The shade under the stand, on half-metre cells: the crowns' shade weighed by how closed
		// the stand is. Under one open-grown tree the ground keeps its sward and gets no litter
		// mat, as an open-grown tree sheds onto grass that keeps growing, so its leaves blow away
		// or rot in the sward; under a closed canopy it is the full shade. The forest floor map
		// and the grass's shade rule (get_stand_shade_at()) both read it.
		const int w = CLAMP(int(Math::ceil(rect.size.x * 2.0f)), 1, 2048);
		const int h = CLAMP(int(Math::ceil(rect.size.y * 2.0f)), 1, 2048);
		LocalVector<float> shade;
		LocalVector<float> &conifer = r_maps.stand_conifer;
		shade.resize(w * h);
		conifer.resize(w * h);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const Vector2 p = rect.position + Vector2((x + 0.5f) * rect.size.x / w, (y + 0.5f) * rect.size.y / h);
				shade[y * w + x] = crown_shade(r_maps.grid, r_maps.crowns, reach, CROWN_CELL, p, &conifer[y * w + x]);
			}
		}
		// The closure of the stand: the mean shade over about 5 m around (a separable box blur).
		const int rad_x = MAX(1, int(Math::round(5.0f * w / rect.size.x)));
		const int rad_y = MAX(1, int(Math::round(5.0f * h / rect.size.y)));
		LocalVector<float> tmp;
		tmp.resize(w * h);
		for (int y = 0; y < h; y++) {
			float sum = 0.0f;
			int n = 0;
			for (int x = -rad_x; x < w + rad_x; x++) {
				const int add = x + rad_x;
				if (add >= 0 && add < w) {
					sum += shade[y * w + add];
					n++;
				}
				const int rem = x - rad_x - 1;
				if (rem >= 0 && rem < w) {
					sum -= shade[y * w + rem];
					n--;
				}
				if (x >= 0 && x < w) {
					tmp[y * w + x] = n > 0 ? sum / n : 0.0f;
				}
			}
		}
		LocalVector<float> &stand = r_maps.stand_shade;
		stand.resize(w * h);
		for (int x = 0; x < w; x++) {
			float sum = 0.0f;
			int n = 0;
			for (int y = -rad_y; y < h + rad_y; y++) {
				const int add = y + rad_y;
				if (add >= 0 && add < h) {
					sum += tmp[add * w + x];
					n++;
				}
				const int rem = y - rad_y - 1;
				if (rem >= 0 && rem < h) {
					sum -= tmp[rem * w + x];
					n--;
				}
				if (y >= 0 && y < h) {
					stand[y * w + x] = n > 0 ? sum / n : 0.0f;
				}
			}
		}
		for (int i = 0; i < w * h; i++) {
			stand[i] = shade[i] * Math::smoothstep(0.25f, 0.65f, stand[i]);
		}
		r_maps.stand_size = Vector2i(w, h);

		if (r_maps.want_floor) {
			// The forest floor for the ground's shader (get_floor_shader_code()): litter cover in
			// red and the conifer share of the cover in green.
			// Needles fall under every crown, not only in a closed stand: an open pine stand (stone
			// pine, Scots pine on heath) keeps a needle mat under and just past each crown, thinning
			// into drifts between them (litterfall falls off within about a crown's height of the
			// stem; Ferrari and Sugita 1996), as needles last two to four years (decay constant k
			// 0.2 to 0.3, Hobbie et al. 2006). Broad leaves under an open-grown tree fall into a sward
			// that keeps growing and rot in it, most within the year (alder, ash, lime, maple: k about
			// 1 or more), so only the closed stand's shade (stand) gives them a mat: no brown disc
			// under a lone alder or willow. The needle-leaved shade blurred over about 2 m carries it
			// past the crown.
			const int lr_x = MAX(1, int(Math::round(2.0f * w / rect.size.x)));
			const int lr_y = MAX(1, int(Math::round(2.0f * h / rect.size.y)));
			LocalVector<float> fall;
			fall.resize(w * h);
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					float sum = 0.0f;
					int n = 0;
					for (int dx = -lr_x; dx <= lr_x; dx++) {
						const int xx = x + dx;
						if (xx >= 0 && xx < w) {
							sum += shade[y * w + xx] * conifer[y * w + xx];
							n++;
						}
					}
					tmp[y * w + x] = n > 0 ? sum / n : 0.0f;
				}
			}
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					float sum = 0.0f;
					int n = 0;
					for (int dy = -lr_y; dy <= lr_y; dy++) {
						const int yy = y + dy;
						if (yy >= 0 && yy < h) {
							sum += tmp[yy * w + x];
							n++;
						}
					}
					fall[y * w + x] = n > 0 ? sum / n : 0.0f;
				}
			}
			Vector<uint8_t> data;
			data.resize(w * h * 2);
			uint8_t *d = data.ptrw();
			// Where litter can lie: not on loose sand (beach, dune, sand sea: the wind and the swash
			// take it, and no stand roots there; as placement thins non-sand plants over 5 to 30 cm of
			// it), nor on faces past the ground's rock slope, where the ground material shows bare
			// rock (soil and sward to 40 degrees, rock past 50) and leaves slide off. Both fade over
			// their range, so the mat thins out rather than ending on a line.
			const TerrainDataMap3D *gm = r_maps.ground;
			const bool any_sand = !r_maps.sand.sand.is_empty();
			const float slope_lo = Math::deg_to_rad(40.0f), slope_hi = Math::deg_to_rad(50.0f);
			for (int i = 0; i < w * h; i++) {
				float litter = MAX(stand[i], 0.9f * Math::smoothstep(0.04f, 0.3f, fall[i]));
				if (litter > 0.0f && (gm || any_sand)) {
					const Vector2 p = rect.position + Vector2((i % w + 0.5f) * rect.size.x / w, (i / w + 0.5f) * rect.size.y / h);
					if (any_sand) {
						litter *= 1.0f - CLAMP((r_maps.sand.sand_at(p) - 0.05f) / 0.25f, 0.0f, 1.0f);
					}
					if (gm && litter > 0.0f) {
						litter *= 1.0f - Math::smoothstep(slope_lo, slope_hi, gm->get_slope_at(Vector3(p.x, 0.0f, p.y)));
					}
				}
				d[i * 2 + 0] = uint8_t(CLAMP(litter, 0.0f, 1.0f) * 255.0f + 0.5f);
				d[i * 2 + 1] = uint8_t(CLAMP(conifer[i], 0.0f, 1.0f) * 255.0f + 0.5f);
			}
			r_maps.floor = Image::create_from_data(w, h, false, Image::FORMAT_RG8, data);
		}
	}

	// Plants beyond their range as ground colour (vegetation_far_map, read by
	// get_floor_shader_code()'s vegetation_far()): the mean colour of the plants on each cell of
	// about 1 m and the share of ground they hide, and a mean range over the rect, so the ground
	// takes over as the plant shader thins them.
	const Rect2 &far_rect = r_maps.far_rect;
	if (!r_maps.want_far || !far_rect.has_area()) {
		return;
	}
	const Vector2i fs(CLAMP(int(Math::ceil(far_rect.size.x)), 1, 2048), CLAMP(int(Math::ceil(far_rect.size.y)), 1, 2048));
	LocalVector<FarCell> cells;
	cells.resize(fs.x * fs.y);
	const float cell_area = (far_rect.size.x / fs.x) * (far_rect.size.y / fs.y);
	float range_sum = 0.0f;
	float cover_sum = 0.0f;
	for (const LocalVector<FarAdd> *list : p_far) {
		for (const FarAdd &f : *list) {
			if (!far_rect.has_point(f.xz)) {
				continue;
			}
			const int fx = CLAMP(int((f.xz.x - far_rect.position.x) / far_rect.size.x * fs.x), 0, fs.x - 1);
			const int fz = CLAMP(int((f.xz.y - far_rect.position.y) / far_rect.size.y * fs.y), 0, fs.y - 1);
			const float c = MIN(f.area / cell_area, 4.0f * f.color.a);
			FarCell &fc = cells[fz * fs.x + fx];
			fc.r += f.color.r * c;
			fc.g += f.color.g * c;
			fc.b += f.color.b * c;
			fc.cover += c;
			fc.range += f.range * c;
			range_sum += f.range * c;
			cover_sum += c;
		}
	}
	if (cover_sum <= 0.0f) {
		return; // Nothing to show far away; another field may own the map.
	}
	// Premultiplied linear colour, stored as its square root in 8 bits (dark plant colours keep
	// their precision; the shader squares it back), so filtering between a patch and bare cells
	// fades the cover without darkening the colour. 8-bit RGBA: the path tracer's material
	// evaluation reads it as the raster does (a half-float map came back white there).
	r_maps.far = Image::create_empty(fs.x, fs.y, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < fs.y; y++) {
		for (int x = 0; x < fs.x; x++) {
			const FarCell &c = cells[y * fs.x + x];
			const float inv = c.cover > 0.0f ? 1.0f / c.cover : 0.0f;
			// Overlapping plants: cover adds as 1 - exp(-sum), like overlapping crowns.
			const float a = 1.0f - Math::exp(-c.cover);
			r_maps.far->set_pixel(x, y, Color(Math::sqrt(c.r * inv * a), Math::sqrt(c.g * inv * a), Math::sqrt(c.b * inv * a), a));
		}
	}
	r_maps.far_range = range_sum / cover_sum;
}

void VegetationField3D::_maps_wants(Maps &r_maps) const {
	r_maps.canopy_losses = canopy_losses;
	r_maps.want_canopy = !weather_map.is_empty() && is_inside_tree();
	r_maps.want_floor = forest_floor_enabled && is_inside_tree();
	r_maps.want_far = true;
	if (r_maps.want_floor) {
		const TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
		r_maps.ground = (map && map->is_baked()) ? map : nullptr;
		if (context_valid) {
			_copy_vector(r_maps.sand.sand, context.sand);
			r_maps.sand.sand_nx = context.sand_nx;
			r_maps.sand.sand_ny = context.sand_ny;
			r_maps.sand.sand_rect = context.sand_rect;
		}
	}
}

// A map (without mipmaps) published again keeps its texture while its size holds. A new texture under a global name makes the uniform sets
// of every material that reads it again and marks everything drawn with them as changed: with the ground's 6,000
// pieces a 30 ms frame, twice a second while tiles stream in.
static void _publish_image(Ref<Texture2D> &r_texture, const Ref<Image> &p_image) {
	Ref<ImageTexture> held = r_texture;
	if (held.is_valid() && held->get_width() == p_image->get_width() && held->get_height() == p_image->get_height() && held->get_format() == p_image->get_format()) {
		held->update(p_image);
	} else {
		r_texture = ImageTexture::create_from_image(p_image);
	}
}

void VegetationField3D::_apply_maps(Maps &p_maps) {
	{
		RWLockWrite guard(crown_lock);
		crowns = p_maps.crowns;
		crown_grid = p_maps.grid;
		max_crown_radius = p_maps.max_radius;
		stand_rect = p_maps.maps_rect;
		stand_size = p_maps.stand_size;
		stand_shade = p_maps.stand_shade;
		stand_conifer = p_maps.stand_conifer;
	}
	if (!is_inside_tree()) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!weather_map.is_empty()) {
		WeatherMap3D *wm = Object::cast_to<WeatherMap3D>(get_node_or_null(weather_map));
		ERR_FAIL_NULL_MSG(wm, "VegetationField3D: weather_map must point to a WeatherMap3D.");
		if (p_maps.canopy.is_valid()) {
			wm->set_canopy_map_rect(p_maps.maps_rect);
			wm->set_canopy_map_image(ImageTexture::create_from_image(p_maps.canopy), p_maps.canopy);
		} else {
			wm->set_canopy_map(Ref<Texture2D>());
		}
	}
	if (forest_floor_enabled && p_maps.floor.is_valid()) {
		// An empty field leaves the floor map alone: another field with crowns may own it.
		_publish_image(floor_texture, p_maps.floor);
		rs->global_shader_parameter_set("forest_floor_map", floor_texture->get_rid());
		rs->global_shader_parameter_set("forest_floor_rect", Vector4(p_maps.maps_rect.position.x, p_maps.maps_rect.position.y, p_maps.maps_rect.size.x, p_maps.maps_rect.size.y));
	}
	if (p_maps.far.is_valid()) {
		_publish_image(far_texture, p_maps.far);
		rs->global_shader_parameter_set("vegetation_far_map", far_texture->get_rid());
		rs->global_shader_parameter_set("vegetation_far_rect", Vector4(p_maps.far_rect.position.x, p_maps.far_rect.position.y, p_maps.far_rect.size.x, p_maps.far_rect.size.y));
		rs->global_shader_parameter_set("vegetation_far_range", p_maps.far_range);
		far_image = p_maps.far;
		far_image_rect = p_maps.far_rect;
		far_image_range = p_maps.far_range;
		if (!plant_color_registered && is_inside_tree()) {
			WorldContracts::register_plant_color(this); // The plants' colour over the ground for WorldGround.albedo_at.
			plant_color_registered = true;
		}
		_publish_far_shade();
		if (far_match_view && far_view_state == 0 && far_view_round == 0) {
			_far_view_start(30);
		}
		if (far_match_view && is_inside_tree()) {
			set_process_internal(true);
		}
	}
}

namespace {

// A density mask texel, bilinear, clamped to its rect; 1 outside it (as _place() reads it).
float cover_mask_at(const Image *p_mask, const Rect2 &p_rect, const Vector2 &p_xz, int p_channel) {
	if (!p_mask || p_mask->is_empty() || !p_rect.has_point(p_xz)) {
		return 1.0f;
	}
	const Vector2 uv = (p_xz - p_rect.position) / p_rect.size;
	const float fx = uv.x * p_mask->get_width() - 0.5f;
	const float fy = uv.y * p_mask->get_height() - 0.5f;
	const int x0 = CLAMP(int(Math::floor(fx)), 0, p_mask->get_width() - 1);
	const int y0 = CLAMP(int(Math::floor(fy)), 0, p_mask->get_height() - 1);
	const int x1 = MIN(x0 + 1, p_mask->get_width() - 1);
	const int y1 = MIN(y0 + 1, p_mask->get_height() - 1);
	const float ax = CLAMP(fx - Math::floor(fx), 0.0f, 1.0f);
	const float ay = CLAMP(fy - Math::floor(fy), 0.0f, 1.0f);
	const Color c = p_mask->get_pixel(x0, y0).lerp(p_mask->get_pixel(x1, y0), ax).lerp(p_mask->get_pixel(x0, y1).lerp(p_mask->get_pixel(x1, y1), ax), ay);
	return c[p_channel];
}

// A biome map's share for one channel: the channel over the channels' sum when that passes 1, so overlapping paint
// splits the ground; 1 outside the map (the field grows there as without one).
float biome_share_at(const Image *p_map, const Rect2 &p_rect, const Vector2 &p_xz, int p_channel) {
	if (p_channel < 0 || !p_map || p_map->is_empty() || !p_rect.has_point(p_xz)) {
		return 1.0f;
	}
	float sum = 0.0f;
	float own = 0.0f;
	for (int c = 0; c < 4; c++) {
		const float v = CLAMP(cover_mask_at(p_map, p_rect, p_xz, c), 0.0f, 1.0f);
		sum += v;
		if (c == p_channel) {
			own = v;
		}
	}
	return sum > 1.0f ? own / sum : own;
}

uint8_t cover_srgb8(float p_c) {
	p_c = CLAMP(p_c, 0.0f, 1.0f);
	const float s = p_c < 0.0031308f ? p_c * 12.92f : 1.055f * Math::pow(p_c, 1.0f / 2.4f) - 0.055f;
	return uint8_t(s * 255.0f + 0.5f);
}

} // namespace

// The plant cover per texel as seen from far above, from the rules rather than placed plants, so it
// reaches every kilometre of the map while only the camera's surroundings are placed (the far
// field colour maps of Frostbite, Andersson 2007, and Far Cry 5, McLaren 2018). Three layers:
// the crowns (expected crown area per square metre through Beer's law with their opacity, as the
// canopy map), the plants under them (their far colours, by the shade and stand type those crowns
// give, as vegetation_far() weighs placed plants) and the grass under those (its rules and far
// colour). The count per square metre is each species' Poisson pattern density times its density
// times its suitability; footprints between species are not modelled at this scale.
void VegetationField3D::_cover_row(void *p_job, uint32_t p_row) {
	const CoverJob &job = *static_cast<const CoverJob *>(p_job);
	const PlaceSetup &setup = *job.setup;
	const TerrainDataMap3D *map = setup.map;
	const Image *mask = setup.mask_img.ptr();
	const float ts2 = setup.tile_size * setup.tile_size;
	(void)ts2;
	// Crowns without a far colour: a sunlit broadleaf or needle crown from above (linear).
	const Vector3 broadleaf(0.045f, 0.075f, 0.025f);
	const Vector3 needles(0.025f, 0.045f, 0.022f);
	for (int x = 0; x < job.w; x++) {
		const Vector2 xz = job.rect.position + Vector2((x + 0.5f) * job.rect.size.x / job.w, (p_row + 0.5f) * job.rect.size.y / job.h);
		const Vector3 p(xz.x, 0.0f, xz.y);
		// Suitability averaged over four points of the texel, so patches smaller than a texel
		// (patch_scale) come out as their mean cover instead of speckle that shimmers far away.
		const Vector2 sub = Vector2(job.rect.size.x / job.w, job.rect.size.y / job.h) * 0.25f;
		const Vector3 subs[4] = { p + Vector3(-sub.x, 0, -sub.y), p + Vector3(sub.x, 0, -sub.y), p + Vector3(-sub.x, 0, sub.y), p + Vector3(sub.x, 0, sub.y) };
		// The ground read once per point for all the species.
		PlantSpecies::Site sites[4];
		for (int i = 0; i < 4; i++) {
			PlantSpecies::read_site(map, subs[i], sites[i]);
		}
		auto suit_at = [&](const PlaceSpecies &p_ps) {
			float sum = 0.0f;
			for (int i = 0; i < 4; i++) {
				const Vector3 &q = subs[i];
				float suit = p_ps.sp->get_site_suitability(sites[i]);
				if (p_ps.sp->get_mask_channel() >= 0 && suit > 0.0f) {
					const float m = CLAMP(cover_mask_at(mask, setup.mask_rect, Vector2(q.x, q.z), p_ps.sp->get_mask_channel()), 0.0f, 1.0f);
					suit *= p_ps.sp->is_mask_invert() ? 1.0f - m : m;
				}
				if (suit > 0.0f && !setup.exclusions.is_empty()) {
					suit *= 1.0f - setup.exclusions.keep_out(Vector2(q.x, q.z));
				}
				if (suit > 0.0f && setup.biome_channel >= 0) {
					suit *= biome_share_at(setup.biome_img.ptr(), setup.biome_rect, Vector2(q.x, q.z), setup.biome_channel);
				}
				// The geology rules placement applies too (dunes, the tidal frame, loose sand), so a plant's far colour
				// lies where the plants stand.
				if (suit > 0.0f && setup.dunes && p_ps.sp->uses_dune()) {
					const float dune = setup.dunes->get_dune_height(q) >= DUNE_SAND_MIN ? float(setup.dunes->get_dune_stability(q)) : -1.0f;
					suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_DUNE, dune);
				}
				if (suit > 0.0f && p_ps.sp->uses_coast()) {
					if (!setup.coast) {
						suit = 0.0f;
					} else {
						suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_TIDE_HEIGHT, float(setup.coast->get_height(q)) - setup.sea_y);
						if (suit > 0.0f) {
							suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_COAST_EXPOSURE, float(setup.coast->get_coast_exposure_at(q)));
						}
						if (suit > 0.0f) {
							suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_BEACH, float(setup.coast->get_beach_at(q)));
						}
					}
				}
				if (suit > 0.0f && setup.coast && !p_ps.sp->uses_dune() && !p_ps.sp->uses_coast() && !p_ps.sp->uses_sand_mobility() && !p_ps.sp->uses_water_table()) {
					suit *= _salt_keep(setup.coast, setup.sea_y, Vector2(q.x, q.z));
				}
				if (suit > 0.0f && p_ps.sp->uses_water_table()) {
					suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_WATER_TABLE, _water_table_at(setup.dunes, Vector2(q.x, q.z)));
				}
				if (suit > 0.0f && p_ps.sp->uses_water_flow()) {
					suit *= p_ps.sp->rule_weight(PlantSpecies::RULE_WATER_FLOW, setup.flow_at(Vector2(q.x, q.z)));
				}
				if (suit > 0.0f && !setup.sand.is_empty() && !p_ps.sp->uses_dune() && !p_ps.sp->uses_coast() && !p_ps.sp->uses_sand_mobility() && !p_ps.sp->uses_water_table()) {
					suit *= 1.0f - CLAMP((setup.sand_at(Vector2(q.x, q.z)) - 0.05f) / 0.25f, 0.0f, 1.0f);
				}
				sum += suit;
			}
			return sum * 0.25f * p_ps.sp->get_density();
		};
		float *cr = const_cast<float *>(job.crowns.ptr()) + (int64_t(p_row) * job.w + x) * 5;
		if (job.pass == 0) {
			// Crowns.
			float k_sum = 0.0f;
			float k_conifer = 0.0f;
			Vector3 crown;
			for (uint32_t s = 0; s < setup.species.size(); s++) {
				const PlaceSpecies &ps = setup.species[s];
				if (job.crown_k[s].is_empty()) {
					continue;
				}
				// In placement order, as the canopy map: a species with a shade or conifer rule (a stand's later trees, its
				// understory and saplings) takes the crowns before it as its shade and conifer share (_shade_at).
				float rule = 1.0f;
				if (ps.sp->uses_shade()) {
					rule *= ps.sp->rule_weight(PlantSpecies::RULE_SHADE, 1.0f - Math::exp(-k_sum));
				}
				if (ps.sp->uses_conifer()) {
					rule *= ps.sp->rule_weight(PlantSpecies::RULE_CONIFER, k_sum > 0.0f ? k_conifer / k_sum : 0.0f);
				}
				const float q = CLAMP(suit_at(ps) * rule, 0.0f, 1.0f) * 10.0f;
				if (q <= 0.0f) {
					continue;
				}
				const int i = MIN(int(q), 9);
				const float k = Math::lerp(job.crown_k[s][i], job.crown_k[s][i + 1], q - i);
				const bool con = ps.sp->is_canopy_conifer();
				const Vector3 c = ps.far_color.a > 0.0f ? Vector3(ps.far_color.r, ps.far_color.g, ps.far_color.b) : (con ? needles : broadleaf);
				crown += c * k;
				k_sum += k;
				k_conifer += con ? k : 0.0f;
			}
			cr[0] = k_sum;
			cr[1] = k_conifer;
			cr[2] = crown.x;
			cr[3] = crown.y;
			cr[4] = crown.z;
			continue;
		}
		const float k_sum = cr[0];
		const float closure = 1.0f - Math::exp(-k_sum);
		const float conifer = k_sum > 0.0f ? cr[1] / k_sum : 0.0f;
		const Vector3 crown = k_sum > 0.0f ? Vector3(cr[2], cr[3], cr[4]) / k_sum : Vector3();
		// The plants under the crowns.
		float c_sum = 0.0f;
		Vector3 plants;
		for (uint32_t s = 0; s < setup.species.size(); s++) {
			const PlaceSpecies &ps = setup.species[s];
			// Crowns are counted above (every canopy species with a crown table, ruled or not).
			if (ps.sp.is_null() || ps.far_color.a <= 0.0f || !job.crown_k[s].is_empty() || (ps.sp->get_canopy_radius() > 0.0f && !ps.sp->uses_shade() && !ps.sp->uses_conifer()) || _context_only(ps.sp.ptr())) {
				continue;
			}
			float suit = suit_at(ps);
			if (ps.sp->uses_shade()) {
				suit *= ps.sp->rule_weight(PlantSpecies::RULE_SHADE, closure);
			}
			if (ps.sp->uses_conifer()) {
				suit *= ps.sp->rule_weight(PlantSpecies::RULE_CONIFER, conifer);
			}
			if (suit <= 0.0f) {
				continue;
			}
			const Vector2 sr = ps.sp->get_scale_range();
			const float rr = 0.5f * ps.sp->get_spacing() * (sr.x + sr.y) * 0.5f;
			const float c = MIN(suit * ps.pattern.points.size() / ts2 * float(Math::PI) * rr * rr * ps.far_color.a, 4.0f * ps.far_color.a);
			plants += Vector3(ps.far_color.r, ps.far_color.g, ps.far_color.b) * c;
			c_sum += c;
		}
		const float a_plants = 1.0f - Math::exp(-c_sum);
		if (c_sum > 0.0f) {
			plants *= job.plant_shade / c_sum;
		}
		// The grass under them, layer by layer from the top: a tall sward in patches over an
		// undercoat that fills the gaps between them reads as the undercoat there, not bare soil.
		float bare = 1.0f;
		Vector3 grass;
		// The light the blades grew in (GrassField3D tints them by it, VegetationLight): the far
		// colours are measured on open flat ground, so they take the same tint here. Without it a
		// meadow in a valley's shade read lighter and yellower past its blades.
		const float light = (1.0f - closure) * VegetationLight::exposure(map, setup.sun_mean, xz.x, xz.y);
		for (uint32_t l = 0; l < job.grass.size(); l++) {
			float gl = 0.0f;
			for (const Vector3 &q : subs) {
				// The sward's own thinning too (loose sand, the tides, burns), so the far colour stops where its blades do.
				gl += CLAMP(job.grass[l]->get_suitability(map, q), 0.0f, 1.0f) * job.grass_nodes[l]->get_burn_cover_at(q) * 0.25f;
			}
			if (job.grass[l]->uses_shade()) {
				gl *= job.grass[l]->rule_weight(PlantSpecies::RULE_SHADE, closure);
			}
			const Color &fc = job.grass_far[l];
			float fr = fc.r, fg = fc.g, fb = fc.b;
			VegetationLight::tint(fr, fg, fb, light);
			grass += Vector3(fr, fg, fb) * (gl * bare);
			bare *= 1.0f - gl;
		}
		float g = 1.0f - bare;
		if (g > 0.0f) {
			grass /= g;
		}
		// Drylands (climate_bare, WorldContracts::bare_patch): the sward and cover plants keep to their clumps, so from
		// afar the ground shows the bare share between them (the patches' mean, as the terrain material draws it).
		float a_cover = a_plants;
		if (job.climate_bare) {
			const float share = WorldContracts::climate_bare_share_at(Vector3(p.x, map ? map->get_height_at(p) : 0.0f, p.z)); // (the cold share follows the ground's height)
			if (share > 0.0f) {
				g *= 1.0f - share;
				a_cover *= 1.0f - share;
			}
			// The climate's dry-season cured share (WorldContracts::climate_cured_share_at, the terrain's cured soil
			// cover and GrassField3D's turf) in the dry season: the far sward straw, the cover plants partly (the evergreen
			// shrubs among them keep green). The grass fields' far colours carry the season's own dryness already.
			const float cured = WorldContracts::climate_cured_share_at(p) * job.dry_season;
			if (cured > 0.0f) {
				grass = grass.lerp(job.cured, 0.9f * cured);
				plants = plants.lerp(job.cured * job.plant_shade, 0.5f * cured);
			}
		}
		const float ground_a = 1.0f - (1.0f - g) * (1.0f - a_cover);
		Vector3 ground = ground_a > 0.0f ? (grass * (g * (1.0f - a_cover)) + plants * a_cover) / ground_a : Vector3();
		const float a = 1.0f - (1.0f - ground_a) * (1.0f - closure);
		const Vector3 col = a > 0.0f ? (ground * (ground_a * (1.0f - closure)) + crown * closure) / a : Vector3();
		uint8_t *o = job.out + (int64_t(p_row) * job.w + x) * 4;
		o[0] = cover_srgb8(col.x);
		o[1] = cover_srgb8(col.y);
		o[2] = cover_srgb8(col.z);
		o[3] = uint8_t(CLAMP(a, 0.0f, 1.0f) * 255.0f + 0.5f);
	}
}

// A canopy species' crowns: their mean shade over its own pattern (the tile, wrapped), as _shade_at() sees them, at
// a kept share of 0, 0.1 ... 1, as -ln(1 - shade) so species add up. Exact for the spacing of a Poisson-disk stand,
// which covers more ground than crowns dropped at random would (Beer's law alone would need a clumping index,
// Nilson 1971).
LocalVector<float> VegetationField3D::_crown_k_table(const PlaceSpecies &p_ps, float p_tile_size) {
	LocalVector<float> out;
	const float ts = p_tile_size;
	const Vector2 sr = p_ps.sp->get_scale_range();
	const float r = p_ps.sp->get_canopy_radius() * (sr.x + sr.y) * 0.5f;
	const float opacity = p_ps.sp->get_canopy_opacity();
	const int grid = CLAMP(int(Math::ceil(ts)), 8, 64);
	out.resize(11);
	for (int qi = 0; qi <= 10; qi++) {
		const float keep = qi / 10.0f;
		double shade = 0.0;
		for (int gy = 0; gy < grid; gy++) {
			for (int gx = 0; gx < grid; gx++) {
				const Vector2 at((gx + 0.5f) * ts / grid, (gy + 0.5f) * ts / grid);
				float transmit = 1.0f;
				for (uint32_t i = 0; i < p_ps.pattern.points.size(); i++) {
					if (p_ps.pattern.ranks[i] >= keep) {
						continue;
					}
					for (int oy = -1; oy <= 1; oy++) {
						for (int ox = -1; ox <= 1; ox++) {
							const float d = (p_ps.pattern.points[i] + Vector2(ox, oy) * ts).distance_to(at) / r;
							if (d < 1.4f) {
								transmit *= 1.0f - opacity * (1.0f - Math::smoothstep(0.6f, 1.4f, d));
							}
						}
					}
				}
				shade += 1.0f - transmit;
			}
		}
		out[qi] = -Math::log(MAX(1.0f - float(shade / (grid * grid)), 1e-4f));
	}
	return out;
}

// The canopy map's cells: each canopy species' k at the cell's mean suitability, and the ground's height.
void VegetationField3D::_canopy_row(void *p_job, uint32_t p_row) {
	CanopyJob &job = *static_cast<CanopyJob *>(p_job);
	const uint64_t row_t0 = OS::get_singleton()->get_ticks_usec();
	const TerrainDataMap3D *map = job.map;
	const Image *mask = job.mask_img.ptr();
	const int S = job.species.size();
	const int n = job.samples;
	const Vector2 cell(job.rect.size.x / job.w, job.rect.size.y / job.h);
	for (int x = 0; x < job.w; x++) {
		const Vector2 xz = job.rect.position + Vector2((x + 0.5f) * cell.x, (p_row + 0.5f) * cell.y);
		const int64_t c = int64_t(p_row) * job.w + x;
		// The ground read once per point for all the species.
		PlantSpecies::Site sites[4];
		if (map) {
			for (int sz = 0; sz < n; sz++) {
				for (int sx = 0; sx < n; sx++) {
					PlantSpecies::read_site(map, Vector3(xz.x + ((sx + 0.5f) / n - 0.5f) * cell.x, 0.0f, xz.y + ((sz + 0.5f) / n - 0.5f) * cell.y), sites[sz * n + sx]);
				}
			}
		}
		// In placement order: a species with a shade or conifer rule (a stand's later trees, its understory and
		// saplings) takes the crowns before it as its shade and conifer share, as placement does (_shade_at).
		float k_before = 0.0f;
		float k_conifer = 0.0f;
		for (int k = 0; k < S; k++) {
			const PlantSpecies *sp = job.sp[k].ptr();
			float sum = 0.0f;
			for (int sz = 0; sz < n; sz++) {
				for (int sx = 0; sx < n; sx++) {
					const Vector3 q(xz.x + ((sx + 0.5f) / n - 0.5f) * cell.x, 0.0f, xz.y + ((sz + 0.5f) / n - 0.5f) * cell.y);
					float suit = map ? sp->get_site_suitability(sites[sz * n + sx]) : 0.0f;
					if (sp->get_mask_channel() >= 0 && suit > 0.0f) {
						const float m = CLAMP(cover_mask_at(mask, job.mask_rect, Vector2(q.x, q.z), sp->get_mask_channel()), 0.0f, 1.0f);
						suit *= sp->is_mask_invert() ? 1.0f - m : m;
					}
					if (suit > 0.0f && !job.exclusions.is_empty()) {
						suit *= 1.0f - job.exclusions.keep_out(Vector2(q.x, q.z));
					}
					if (suit > 0.0f && job.biome_channel >= 0) {
						suit *= biome_share_at(job.biome_img.ptr(), job.biome_rect, Vector2(q.x, q.z), job.biome_channel);
					}
					sum += suit;
				}
			}
			float rule = 1.0f;
			if (sp->uses_shade()) {
				rule *= sp->rule_weight(PlantSpecies::RULE_SHADE, 1.0f - Math::exp(-k_before));
			}
			if (sp->uses_conifer()) {
				rule *= sp->rule_weight(PlantSpecies::RULE_CONIFER, k_before > 0.0f ? k_conifer / k_before : 0.0f);
			}
			const float qv = CLAMP(sum / (n * n) * sp->get_density() * rule, 0.0f, 1.0f) * 10.0f;
			float kv = 0.0f;
			if (qv > 0.0f) {
				const int i = MIN(int(qv), 9);
				kv = Math::lerp(job.crown_k[k][i], job.crown_k[k][i + 1], qv - i);
			}
			// Surveyed trees: a complete survey lists every tree in its area, so none of the site rules' is there (as
			// placement keeps generated crowned plants out); elsewhere they add to them.
			if (job.known_complete && job.known_area.has_point(xz)) {
				kv = 0.0f;
			}
			if (!job.known_k.is_empty()) {
				kv += job.known_k[c * S + k];
			}
			k_before += kv;
			k_conifer += job.species[k].conifer ? kv : 0.0f;
			job.k[c * S + k] = uint8_t(CLAMP(kv / CANOPY_K_MAX * 255.0f + 0.5f, 0.0f, 255.0f));
		}
		job.ground[c] = map ? map->get_height_at(Vector3(xz.x, 0.0f, xz.y)) : 0.0f;
	}
	job.row_usec.add(OS::get_singleton()->get_ticks_usec() - row_t0);
}

/* Far trees (docs/ideas/steep-ranges.md, "Forest impostor band") */

void VegetationField3D::set_far_trees(bool p_on) {
	far_trees = p_on;
	if (!far_trees) {
		_free_far_trees();
	}
}

void VegetationField3D::set_far_trees_range(float p_range) {
	far_trees_range = MAX(p_range, 0.0f);
	_free_far_trees(); // Rebuilt on the next update.
}

// Where a species' far trees begin: where its streamed tail starts fading (3/4 of its reach), or where the streamed
// tiles stop when that comes first; a species without a tail, at its range.
float VegetationField3D::_far_tree_start(const FarTreeKind &p_kind) const {
	if (p_kind.reach <= p_kind.range) {
		return p_kind.range;
	}
	const float cut = streaming ? stream_radius : 1e30f;
	return MIN(0.75f * p_kind.reach, cut);
}

// Where a species' surveyed trees pass to the far trees. The streamed tail never thins them (rank 0), but the plant
// shader shrinks them away once its keep x 1.12 falls under 0.12 (vegetation_far_scale()): at d0 / sqrt(0.107) = 1.53
// ranges on a tail, 93% of the range without one. The far tree stands at the same place and size from there on, so
// the two overlap unseen while the near one goes. Past stream_radius they stand wherever no streamed tile does
// (_streamed_draws()), however far the species' range goes on.
float VegetationField3D::_far_known_start(const FarTreeKind &p_kind) const {
	return MIN(MIN(_far_tree_start(p_kind), _far_known_end(p_kind)), streaming ? stream_radius : 1e30f);
}

float VegetationField3D::_far_known_end(const FarTreeKind &p_kind) {
	return (p_kind.reach <= p_kind.range ? 0.93f : 1.53f) * p_kind.range;
}

// Whether a streamed tile in the scene draws the species' plants at p_xz. Tiles are whole and stay a tile and a half past
// stream_radius (so none comes and goes at the edge), so past the radius some ground still has its streamed trees: a far
// tree there would be the same tree a second time.
bool VegetationField3D::_streamed_draws(const Vector2 &p_xz, int p_field_species) const {
	if (!streaming || p_field_species < 0) {
		return false;
	}
	const float ts = stream_setup.tile_size;
	StreamTile *const *t = stream_tiles.getptr(Vector2i(int(Math::floor(p_xz.x / ts)), int(Math::floor(p_xz.y / ts))));
	return t && (*t)->shows(p_field_species);
}

// The streamed tiles over each far tile and which of the canopy's species each draws, as one number per far tile (none
// there: no entry): a far tile built under another is built again. Every view's tiles are in it, not the camera's alone.
void VegetationField3D::_far_near_keys(HashMap<Vector3i, uint64_t> &r_keys) const {
	if (!streaming) {
		return;
	}
	const float ts = stream_setup.tile_size;
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		uint64_t h = 0;
		for (const FarTreeKind &kind : far_tree_kinds) {
			if (kind.valid && kind.field_species >= 0 && kv.value->shows(kind.field_species)) {
				h = hash64_murmur3_64((uint64_t(uint32_t(kv.key.x)) << 32) ^ uint64_t(uint32_t(kv.key.y)) ^ (uint64_t(kind.field_species + 1) << 48), h + 1);
			}
		}
		if (h == 0) {
			continue;
		}
		for (int level = 0; level < FAR_SHELL_LEVELS; level++) {
			const float size = FAR_SHELL_TILE * float(1 << (2 * level));
			const Vector2i lo(int(Math::floor(kv.key.x * ts / size)), int(Math::floor(kv.key.y * ts / size)));
			const Vector2i hi(int(Math::ceil((kv.key.x + 1) * ts / size)), int(Math::ceil((kv.key.y + 1) * ts / size)));
			for (int z = lo.y; z < hi.y; z++) {
				for (int x = lo.x; x < hi.x; x++) {
					uint64_t *have = r_keys.getptr(Vector3i(x, z, level));
					if (have) {
						*have += h; // In any order.
					} else {
						r_keys.insert(Vector3i(x, z, level), h);
					}
				}
			}
		}
	}
}

// Where the far trees begin round the stream centre: the nearest species' start.
float VegetationField3D::_tree_end() const {
	float start = 1e30f;
	for (const FarTreeKind &kind : far_tree_kinds) {
		if (kind.valid) {
			start = MIN(start, canopy_known.is_empty() ? _far_tree_start(kind) : _far_known_start(kind));
		}
	}
	return start >= 1e30f ? 0.0f : start;
}

void VegetationField3D::_free_far_trees() {
	far_tree_tiles.clear();
	if (far_tree_root) {
		remove_child(far_tree_root);
		memdelete(far_tree_root); // and its MultiMeshInstance3D children
		far_tree_root = nullptr;
	}
	far_tree_mmi.clear();
	far_tree_dirty = false;
	far_tree_count = 0;
	far_tree_skyline_count = 0;
}

// A species' look, recoloured and baked the first time a tree uses it: the raster impostor, or with p_traced the
// mesh the path tracer draws.
Ref<Mesh> VegetationField3D::_far_tree_look(int p_species, int p_look) {
	FarTreeKind &kind = far_tree_kinds[p_species];
	if (!kind.valid || p_look < 0 || p_look >= int(kind.impostor.size())) {
		return Ref<Mesh>();
	}
	if (kind.traced[p_look].is_null()) {
		kind.traced[p_look] = kind.recolor ? _far_hull_recolor(kind.source, kind.look_leaf[p_look], kind.look_keep[p_look]) : kind.source;
	}
	if (far_trees_traced) {
		return kind.traced[p_look];
	}
	if (kind.impostor[p_look].is_null()) {
		Ref<ArrayMesh> imp = PlantGenerator::make_impostor(kind.traced[p_look], 8, 64);
		if (imp.is_valid()) {
			imp->set_meta(SNAME("impostor_of"), kind.traced[p_look]);
			kind.impostor[p_look] = imp;
		}
	}
	return kind.impostor[p_look];
}

// The tiles' trees into one MultiMesh per species and look.
void VegetationField3D::_far_trees_publish() {
	if (!far_tree_dirty) {
		return;
	}
	far_tree_dirty = false;
	const int SV = int(far_tree_kinds.size()) * FAR_TREE_VARIANTS;
	if (int(far_tree_mmi.size()) != SV) {
		for (MultiMeshInstance3D *mmi : far_tree_mmi) {
			if (mmi) {
				mmi->get_parent()->remove_child(mmi);
				memdelete(mmi);
			}
		}
		far_tree_mmi.clear();
		far_tree_mmi.resize(SV);
		for (int i = 0; i < SV; i++) {
			far_tree_mmi[i] = nullptr;
		}
	}
	far_tree_count = 0;
	far_tree_skyline_count = 0;
	for (const KeyValue<Vector3i, FarTreeTile> &kv : far_tree_tiles) {
		far_tree_skyline_count += kv.value.skyline_trees;
	}
	for (int sv = 0; sv < SV; sv++) {
		int n = 0;
		for (const KeyValue<Vector3i, FarTreeTile> &kv : far_tree_tiles) {
			if (uint32_t(sv) < kv.value.xforms.size()) {
				n += kv.value.xforms[sv].size();
			}
		}
		MultiMeshInstance3D *mmi = far_tree_mmi[sv];
		const Ref<Mesh> mesh = n > 0 ? _far_tree_look(sv / FAR_TREE_VARIANTS, sv % FAR_TREE_VARIANTS) : Ref<Mesh>();
		if (n == 0 || mesh.is_null()) {
			if (mmi) {
				mmi->get_multimesh()->set_instance_count(0);
			}
			continue;
		}
		if (!far_tree_root) {
			far_tree_root = memnew(Node3D);
			far_tree_root->set_name("FarTrees");
			add_child(far_tree_root, false, INTERNAL_MODE_BACK);
			far_tree_root->set_as_top_level(true);
			far_tree_root->set_global_transform(Transform3D());
		}
		if (!mmi) {
			mmi = memnew(MultiMeshInstance3D);
			Ref<MultiMesh> mm;
			mm.instantiate();
			mm->set_transform_format(MultiMesh::TRANSFORM_3D);
			mmi->set_multimesh(mm);
			far_tree_root->add_child(mmi);
			far_tree_mmi[sv] = mmi;
		}
		const Ref<MultiMesh> mm = mmi->get_multimesh();
		if (mm->get_mesh() != mesh) {
			mm->set_mesh(mesh);
		}
		mm->set_instance_count(n);
		int i = 0;
		for (const KeyValue<Vector3i, FarTreeTile> &kv : far_tree_tiles) {
			if (uint32_t(sv) >= kv.value.xforms.size()) {
				continue;
			}
			for (const Transform3D &t : kv.value.xforms[sv]) {
				mm->set_instance_transform(i++, t);
			}
		}
		far_tree_count += n;
	}
}

// The share of a crown's lobes kept with p_leaves of its leaves on: what hides the sky, leaves and wood together under
// Beer's law (k 0.5), against the crown in full leaf. Leaf area index 5 and wood (stem and branch) area index 0.7, as
// measured in winter in temperate broadleaf stands (Breda 2003, "Ground-based measurements of leaf area index", J. Exp.
// Bot. 54), so a bare crown keeps about a third of its cover: its twigs.
float VegetationField3D::_crown_cover_share(float p_leaves) {
	return TreeGenerator::crown_cover_share(p_leaves); // One formula for the streamed hulls and the far trees.
}

// The crown hull's lobes recoloured to p_leaf (linear: the hull's colour in leaf times the season's look), each
// keeping its shade, and only p_keep of them kept (each by a hashed rank, as SpeedTree's seasons pick each leaf's
// state by chance: the crown thins lobe by lobe as leaves fall, real geometry, nothing faded); the stem as it is.
// The hull's own meta (TreeGenerator's crown hull) says which vertices are lobes (12 each) and their colour before
// shading.
Ref<Mesh> VegetationField3D::_far_hull_recolor(const Ref<Mesh> &p_hull, const Vector3 &p_leaf, float p_keep) {
	const Color now = p_hull->get_meta(SNAME("tree_far_hull_leaf"), Color());
	const int lobes = p_hull->get_meta(SNAME("tree_far_hull_lobe_vertices"), 0);
	if (lobes <= 0 || p_hull->get_surface_count() != 1) {
		return p_hull;
	}
	Array arr = p_hull->surface_get_arrays(0);
	PackedColorArray cols = arr[Mesh::ARRAY_COLOR];
	if (cols.size() < lobes) {
		return p_hull;
	}
	const Vector3 k(p_leaf.x / MAX(now.r, 1e-4f), p_leaf.y / MAX(now.g, 1e-4f), p_leaf.z / MAX(now.b, 1e-4f));
	Color *w = cols.ptrw();
	for (int i = 0; i < lobes; i++) {
		w[i] = Color(w[i].r * k.x, w[i].g * k.y, w[i].b * k.z, w[i].a);
	}
	arr[Mesh::ARRAY_COLOR] = cols;
	// The lobes kept: those whose hashed rank is under p_keep, by the hull's own hash (TreeGenerator's crown hull keeps
	// those under its share, tree_far_hull_lobe_keep, and leaves every lobe's vertices in place), so the far trees keep
	// the same lobes a hull built for p_keep would, and the seam matches. Every lobe has the same 20 faces on its 12
	// vertices, so the lobe indices are laid again from lobe 0's (always kept): a far tree in a leafier band than the
	// generator's season gets back the lobes its hull dropped. The stem's faces stay as they are.
	const float hull_keep = p_hull->get_meta(SNAME("tree_far_hull_lobe_keep"), 1.0f);
	const float keep = CLAMP(p_keep, 0.0f, 1.0f);
	if (Math::abs(keep - hull_keep) > 0.001f) {
		const PackedInt32Array idx = arr[Mesh::ARRAY_INDEX];
		LocalVector<int> pattern; // lobe 0's faces
		PackedInt32Array out;
		for (int t = 0; t + 2 < idx.size(); t += 3) {
			if (idx[t] < 12) {
				pattern.push_back(idx[t]);
				pattern.push_back(idx[t + 1]);
				pattern.push_back(idx[t + 2]);
			}
		}
		if (pattern.size() == 60) {
			for (int lobe = 0; lobe < lobes / 12; lobe++) {
				// At least one lobe stays: a crown never vanishes whole.
				if (lobe > 0 && float(hash_murmur3_one_32(uint32_t(lobe), 0x6c6f6265u) & 0xffffu) / 65535.0f >= keep) {
					continue;
				}
				for (const int v : pattern) {
					out.push_back(v + lobe * 12);
				}
			}
			for (int t = 0; t + 2 < idx.size(); t += 3) {
				if (idx[t] >= lobes) {
					out.push_back(idx[t]);
					out.push_back(idx[t + 1]);
					out.push_back(idx[t + 2]);
				}
			}
			arr[Mesh::ARRAY_INDEX] = out;
		}
	}
	Ref<ArrayMesh> m;
	m.instantiate();
	m->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arr);
	m->surface_set_material(0, p_hull->surface_get_material(0));
	m->set_meta(SNAME("tree_far_hull_leaf"), Color(p_leaf.x, p_leaf.y, p_leaf.z));
	m->set_meta(SNAME("tree_far_hull_leaf_full"), p_hull->get_meta(SNAME("tree_far_hull_leaf_full"), Color()));
	m->set_meta(SNAME("tree_far_hull_lobe_vertices"), lobes);
	m->set_meta(SNAME("tree_far_hull_lobe_keep"), keep);
	return m;
}

// A key of the season colours per band and species (to 1/64), so the far trees bake again only when they change.
uint32_t VegetationField3D::_far_tree_season_key() const {
	uint32_t h = hash_murmur3_one_32(uint32_t(canopy_bands));
	for (const Vector3 &c : canopy_band_season) {
		h = hash_murmur3_one_32(uint32_t(c.x * 64.0f + 0.5f) | (uint32_t(c.y * 64.0f + 0.5f) << 10) | (uint32_t(c.z * 64.0f + 0.5f) << 20), h);
	}
	return hash_fmix32(h);
}

// Per canopy species: an octahedral impostor (Brucks 2018; PlantGenerator.make_impostor) of its crown hull (trees.md
// 9b, Livny et al. 2011: the shape and colour the trees hand over to at their range), and the hull itself for the
// path tracer, which needs real geometry for its shadows and sky. Without a hull, the species' last mesh.
// Broadleaves follow the season as the canopy map does (WorldWeather.season_at at its heights, TreeGenerator.
// get_leaf_season: leaf-out, autumn colour, leaf fall, bare twigs): the hull's lobes are recoloured to each season
// band's crown colour relative to the crown in leaf, one look per distinct colour (at most FAR_TREE_VARIANTS), and
// each tree takes its band's look at its height. Baked again when the canopy map's season colours change.
void VegetationField3D::_far_tree_kinds() {
	far_tree_kinds_built = true;
	far_tree_season_key = _far_tree_season_key();
	far_tree_kinds.clear();
	far_tree_kinds.resize(canopy_sp.size());
	const int S = canopy_species.size();
	const bool banded = canopy_bands > 0 && int(canopy_band_season.size()) == canopy_bands * S && int(canopy_autumn.size()) == S && S == int(canopy_sp.size());
	for (uint32_t s = 0; s < canopy_sp.size(); s++) {
		FarTreeKind &kind = far_tree_kinds[s];
		const PlaceSpecies *ps = nullptr;
		for (const PlaceSpecies &q : stream_setup.species) {
			if (q.sp == canopy_sp[s]) {
				ps = &q;
				kind.field_species = int(&q - stream_setup.species.ptr());
				break;
			}
		}
		if (!ps || ps->meshes.is_empty() || ps->meshes[0].is_null() || ps->range <= 0.0f) {
			continue;
		}
		const Ref<Mesh> first = ps->meshes[0];
		Ref<Mesh> traced = first->has_meta(SNAME("tree_far_hull")) ? Ref<Mesh>(first->get_meta(SNAME("tree_far_hull"))) : Ref<Mesh>();
		if (traced.is_null()) {
			traced = ps->meshes[ps->meshes.size() - 1];
		}
		// The looks: one per distinct season colour and lobe share over the bands (3/32 of the crown's colour in
		// leaf apart); baked when a tree first uses one (_far_tree_look).
		LocalVector<Vector3> look_leaf;
		LocalVector<float> look_keep;
		const bool seasonal = banded && canopy_species[s].preset >= 0 && traced->has_meta(SNAME("tree_far_hull_lobe_vertices"));
		if (seasonal) {
			// As the hull colours itself for the generator's season (TreeGenerator's crown hull): the leaves in leaf,
			// turned toward the autumn colour (at their brightness), then toward the bare crown's bark colour as the
			// leaves fall or before they come out.
			const Color full_c = traced->get_meta(SNAME("tree_far_hull_leaf_full"), Color());
			const Vector3 full(full_c.r, full_c.g, full_c.b);
			const int lobes = traced->get_meta(SNAME("tree_far_hull_lobe_vertices"), 0);
			const PackedColorArray hull_cols = traced->get_surface_count() > 0 ? PackedColorArray(traced->surface_get_arrays(0)[Mesh::ARRAY_COLOR]) : PackedColorArray();
			const Color bark = lobes < hull_cols.size() ? hull_cols[lobes] / 0.55f : Color(0.1f, 0.08f, 0.06f); // the stem: bark x 0.55
			const Color bare_c = bark.linear_to_srgb().lerp(Color(0.25f, 0.23f, 0.2f), 0.3f).srgb_to_linear();
			const Vector3 bare(bare_c.r, bare_c.g, bare_c.b);
			const Color leaf_gen = Color(0.16f, 0.3f, 0.08f).srgb_to_linear();
			const float lum = full.dot(Vector3(0.2126f, 0.7152f, 0.0722f));
			const Vector3 turned = canopy_autumn[s] * (lum / MAX(leaf_gen.get_luminance(), 1e-4f));
			kind.band_look.resize(canopy_bands);
			for (int b = 0; b < canopy_bands; b++) {
				const Vector3 st = canopy_band_season[b * S + s]; // out, autumn, fallen
				const float blend = st.z >= 1.0f ? 0.0f : CLAMP((st.y - st.z) / (1.0f - st.z), 0.0f, 1.0f);
				const Vector3 leaf = full.lerp(turned, blend).lerp(bare, CLAMP(st.z * 0.85f + (1.0f - st.x) * 0.85f, 0.0f, 1.0f));
				const float keep = _crown_cover_share(st.x * (1.0f - st.z));
				int best = -1;
				float best_d = 1e30f;
				for (uint32_t l = 0; l < look_leaf.size(); l++) {
					const float d = (look_leaf[l] - leaf).abs().dot(Vector3(1, 1, 1)) / MAX(full.x + full.y + full.z, 1e-4f) + Math::abs(look_keep[l] - keep);
					if (d < best_d) {
						best_d = d;
						best = int(l);
					}
				}
				if (best < 0 || (best_d > 3.0f / 32.0f && int(look_leaf.size()) < FAR_TREE_VARIANTS)) {
					best = look_leaf.size();
					look_leaf.push_back(leaf);
					look_keep.push_back(keep);
				}
				kind.band_look[b] = uint8_t(best);
			}
			kind.recolor = true;
			kind.look_leaf = look_leaf;
			kind.look_keep = look_keep;
		} else {
			look_leaf.push_back(Vector3());
		}
		kind.source = traced;
		kind.impostor.resize(look_leaf.size());
		kind.traced.resize(look_leaf.size());
		kind.valid = true;
		kind.scale = ps->sp->get_scale_range();
		kind.radius = ps->sp->get_canopy_radius() * 0.5f * (kind.scale.x + kind.scale.y);
		kind.opacity = CLAMP(ps->sp->get_canopy_opacity(), 0.05f, 1.0f);
		kind.d0 = 0.5f * ps->range;
		kind.range = ps->range;
		kind.reach = ps->reach;
		kind.dry_rooted = ps->sp->get_rule_range(PlantSpecies::RULE_WATER_DEPTH).y + ps->sp->get_rule_fade(PlantSpecies::RULE_WATER_DEPTH) <= 0.1f;
		kind.top = traced.is_valid() ? MAX(float(_rest_aabb(traced).get_end().y), 0.0f) : 0.0f;
		kind.skyline = bool(ps->sp->get_meta(SNAME("far_skyline"), true));
	}
}

// Returns true while tiles are still to build.
bool VegetationField3D::_update_far_trees(const Vector2 &p_centre, uint64_t p_t0, uint64_t p_budget) {
	if (!far_trees || !stream_setup_valid || !stream_setup.map || canopy_w <= 0 || canopy_sp.is_empty()) {
		if (!far_tree_tiles.is_empty()) {
			_free_far_trees();
		}
		return false;
	}
	if (far_tree_kinds_built && far_tree_season_key != _far_tree_season_key()) {
		far_tree_kinds_built = false; // A new day of the season changed the crowns' colours: baked again.
		_free_far_trees();
	}
	if (!far_tree_kinds_built) {
		_far_tree_kinds();
		return true;
	}
	const float start = _tree_end();
	const float end = far_trees_range;
	if (start <= 0.0f || end <= start) {
		if (!far_tree_tiles.is_empty()) {
			_free_far_trees();
		}
		return false;
	}
	if (far_trees_traced != impostors_traced) {
		far_trees_traced = impostors_traced;
		_free_far_trees(); // the other mesh: built again
	}
	struct Want {
		Vector3i key;
		float d;
		uint64_t near_key;
		bool now; // The streamed trees over it came or went: built in this frame, so none is missing or there twice.
		bool operator<(const Want &o) const { return now != o.now ? now : d < o.d; }
	};
	LocalVector<Want> want;
	HashSet<Vector3i> wanted;
	// How far from the centre a streamed tile's plants change what the far trees draw, whichever view has it streamed.
	float near_end = 0.0f;
	LocalVector<float> shrink_ends; // Of the species without a tail: gone in the range's last 7%.
	for (const FarTreeKind &kind : far_tree_kinds) {
		if (!kind.valid) {
			continue;
		}
		near_end = MAX(near_end, MAX(_far_known_end(kind), kind.reach));
		if (!canopy_known.is_empty() && kind.reach <= kind.range) {
			shrink_ends.push_back(_far_known_end(kind));
		}
	}
	HashMap<Vector3i, uint64_t> near_keys;
	_far_near_keys(near_keys);
	// A quadtree of the far shell's tile sizes: a tile nearer than its level's split gives way to its 4 x 4 smaller
	// ones, so each place is in one tile and no tree is drawn by two (as rings of tiles overlapping at the splits did).
	constexpr int TOP = FAR_SHELL_LEVELS - 1;
	LocalVector<Vector3i> open;
	{
		const float size = FAR_SHELL_TILE * float(1 << (2 * TOP));
		const Vector2i lo(int(Math::floor((p_centre.x - end) / size)), int(Math::floor((p_centre.y - end) / size)));
		const Vector2i hi(int(Math::floor((p_centre.x + end) / size)), int(Math::floor((p_centre.y + end) / size)));
		for (int z = lo.y; z <= hi.y; z++) {
			for (int x = lo.x; x <= hi.x; x++) {
				open.push_back(Vector3i(x, z, TOP));
			}
		}
	}
	while (!open.is_empty()) {
		const Vector3i k = open[open.size() - 1];
		open.resize(open.size() - 1);
		const float size = FAR_SHELL_TILE * float(1 << (2 * k.z));
		const float cell = size / FAR_SHELL_CELLS;
		const Vector2 p0(k.x * size, k.y * size);
		const Vector2 nearest(CLAMP(p_centre.x, p0.x, p0.x + size), CLAMP(p_centre.y, p0.y, p0.y + size));
		const float d_near = nearest.distance_to(p_centre);
		const float d_far = Vector2(MAX(Math::abs(p_centre.x - p0.x), Math::abs(p_centre.x - p0.x - size)), MAX(Math::abs(p_centre.y - p0.y), Math::abs(p_centre.y - p0.y - size))).length();
		if (d_near > end || d_far < start || !canopy_rect.intersects(Rect2(p0, Vector2(size, size)))) {
			continue;
		}
		if (k.z > 0 && d_near < FAR_SHELL_SPLIT[k.z - 1]) {
			for (int c = 0; c < 16; c++) {
				open.push_back(Vector3i(k.x * 4 + (c & 3), k.y * 4 + (c >> 2), k.z - 1));
			}
			continue;
		}
		wanted.insert(k);
		const FarTreeTile *have = far_tree_tiles.getptr(k);
		// On the band's inner or outer edge: built again once the centre has moved a cell (each tree's thinning and
		// widening follow its distance, so the inner edge keeps meeting the streamed tail).
		const bool edge = d_near < start + cell * 2.0f || d_far > end;
		// The skyline from another eye (up or down as well as across) is another: built again once the eye has moved
		// a tenth of the way, as the streamed tiles' skyline trees (trees.md 9c).
		const bool eye_moved = stream_eye_valid && (!have || !have->built_eye_valid || have->built_eye.distance_to(stream_eye) > 0.1f * MAX(d_near, 1.0f));
		const uint64_t *over = d_near < near_end ? near_keys.getptr(k) : nullptr;
		const uint64_t near_key = over ? *over : 0;
		const bool now = have && have->near_key != near_key;
		// Under streamed trees that shrink away as the centre leaves them, the far ones take their place within a
		// hundredth of that distance: before they are a seventh smaller.
		bool shrinking = false;
		for (uint32_t i = 0; i < shrink_ends.size() && over && have && !shrinking; i++) {
			const float moved = have->built_at.distance_to(p_centre);
			shrinking = moved > 0.01f * shrink_ends[i] && d_near - moved < shrink_ends[i] && d_far + moved > shrink_ends[i];
		}
		if (!have || now || shrinking || (edge && have->built_at.distance_to(p_centre) > cell) || have->built_at.distance_to(p_centre) > 0.1f * MAX(d_near, 1.0f) || eye_moved) {
			want.push_back({ k, d_near, near_key, now });
		}
	}
	want.sort();
	bool busy = false;
	const bool first = far_tree_tiles.is_empty();
	for (const Want &w : want) {
		if (!first && !w.now && OS::get_singleton()->get_ticks_usec() - p_t0 > p_budget) {
			busy = true;
			break;
		}
		FarTreeTile tile;
		tile.near_key = w.near_key;
		tile.built_at = p_centre;
		tile.built_eye = stream_eye;
		tile.built_eye_valid = stream_eye_valid;
		_build_far_tree_tile(w.key, p_centre, start, tile);
		FarTreeTile *have = far_tree_tiles.getptr(w.key);
		if (have) {
			*have = tile;
		} else {
			far_tree_tiles.insert(w.key, tile);
		}
		far_tree_dirty = true;
	}
	LocalVector<Vector3i> drop;
	for (const KeyValue<Vector3i, FarTreeTile> &kv : far_tree_tiles) {
		// Kept until the tiles that take its place are all built: the same trees at the same places meanwhile.
		if (!busy && !wanted.has(kv.key)) {
			drop.push_back(kv.key);
		}
	}
	for (const Vector3i &k : drop) {
		far_tree_tiles.erase(k);
		far_tree_dirty = true;
	}
	_far_trees_publish();
	return busy;
}

// One tile of far trees. Each canopy cell whose centre lies in the tile holds, per species, its crowns' share of the
// cell's shade k as trees: crowns at random (a Poisson field) shade 1 - e^-(n a o) of the ground, so n = k A / (a o)
// for crowns of area a and opacity o. Each tree is kept while its hashed rank is under the streamed tail's own
// inverse-square thinning at its distance ((d0 / d)^2, d0 half the species' range: a projected density about
// constant), so the far trees continue the tail's density where it ends; inside the tail's reach only the share the
// tail has faded out is drawn here. Survivors widen by 1 / sqrt(keep) (at most 1.6, a third as much upward so the
// skyline does not rise), as the tail's do; past 3/4 of far_trees_range they fade out without widening, onto the
// ground's canopy band. A surveyed forest is the trees that are there, not a density to hold, so its trees thin only
// once too small to see one by one.
void VegetationField3D::_build_far_tree_tile(const Vector3i &p_key, const Vector2 &p_centre, float p_start, FarTreeTile &r_tile) {
	r_tile.trees = 0;
	r_tile.skyline_trees = 0;
	TerrainDataMap3D *map = stream_setup.map;
	const int S = canopy_species.size();
	if (!map || S == 0 || int(far_tree_kinds.size()) != S) {
		return;
	}
	const float size = FAR_SHELL_TILE * float(1 << (2 * p_key.z));
	const Rect2 tile(Vector2(p_key.x, p_key.y) * size, Vector2(size, size));
	const Vector2 cs(canopy_rect.size.x / canopy_w, canopy_rect.size.y / canopy_h);
	const int x0 = MAX(0, int(Math::floor((tile.position.x - canopy_rect.position.x) / cs.x - 0.5f)));
	const int x1 = MIN(canopy_w - 1, int(Math::ceil((tile.position.x + size - canopy_rect.position.x) / cs.x - 0.5f)));
	const int z0 = MAX(0, int(Math::floor((tile.position.y - canopy_rect.position.y) / cs.y - 0.5f)));
	const int z1 = MIN(canopy_h - 1, int(Math::ceil((tile.position.y + size - canopy_rect.position.y) / cs.y - 0.5f)));
	const float area = cs.x * cs.y;
	const float fade_from = 0.75f * far_trees_range;
	LocalVector<float> kind_start, known_start, known_end;
	kind_start.resize(S);
	known_start.resize(S);
	known_end.resize(S);
	for (int s = 0; s < S; s++) {
		kind_start[s] = _far_tree_start(far_tree_kinds[s]);
		known_start[s] = _far_known_start(far_tree_kinds[s]);
		known_end[s] = _far_known_end(far_tree_kinds[s]);
	}
	// Surveyed trees stay one by one while they can be seen: thinned only past where a crown is FAR_KNOWN_ANGLE wide,
	// nearer when the survey holds more than FAR_KNOWN_BUDGET of them (that distance by the root of the share, as the
	// trees inside it go with its square).
	const float known_share = MIN(1.0f, Math::sqrt(float(FAR_KNOWN_BUDGET) / float(MAX(canopy_known.size(), 1u))));
	LocalVector<LocalVector<Transform3D>> &xforms = r_tile.xforms; // Per species and look
	xforms.resize(S * FAR_TREE_VARIANTS);
	// One far tree of species p_s at p_q, scale p_sc and yaw p_yaw (0..1), drawn when p_kept (under the thinning), else
	// only while its crown breaks the skyline.
	auto emit = [&](int p_s, const Vector2 &q, float sc, float p_yaw, bool p_kept, float tail, float drawn) {
		const FarTreeKind &kind = far_tree_kinds[p_s];
		bool on_skyline = false;
		float y = 0.0f;
		if (!p_kept) {
			// Thinned, unless its crown breaks the skyline from the eye (trees.md 9c: silhouettes are what a
			// simplified far view keeps; Luebke and Erikson 1997, Sander et al. 2000). The ground band past the trees
			// has colour but no outline, so a ridge's crowns stay to the band's end. Where the streamed tail still
			// draws, it keeps its own skyline trees.
			if (!kind.skyline || kind.top <= 0.0f || !stream_eye_valid || drawn > 0.0f) {
				return;
			}
			y = map->get_height_at(Vector3(q.x, 0.0f, q.y));
			if (!Math::is_finite(y) || !_on_skyline(map, stream_eye, Vector3(q.x, y + kind.top * sc, q.y), true)) {
				return;
			}
			on_skyline = true;
		} else {
			y = map->get_height_at(Vector3(q.x, 0.0f, q.y));
			if (!Math::is_finite(y)) {
				return;
			}
		}
		const float widen = on_skyline ? 1.0f : MIN(1.0f / Math::sqrt(MAX(tail, 1e-4f)), 1.6f); // not part of the thinned tail
		if (kind.dry_rooted && WorldContracts::water()->height_at(Vector3(q.x, y, q.y)) > y - DRY_ROOT_MARGIN) {
			return; // Off open water, as the streamed trees (the canopy map's cells are wider than a stream).
		}
		Basis b(Vector3(0, 1, 0), p_yaw * Math::TAU);
		b.scale_local(Vector3(sc * widen, sc * (1.0f + (widen - 1.0f) / 3.0f), sc * widen));
		int look = 0;
		if (!kind.band_look.is_empty()) {
			const int band = CLAMP(int((y - canopy_ground_range.x) / CANOPY_SEASON_STEP + 0.5f), 0, int(kind.band_look.size()) - 1);
			look = MIN(int(kind.band_look[band]), int(kind.impostor.size()) - 1);
		}
		xforms[p_s * FAR_TREE_VARIANTS + look].push_back(Transform3D(b, Vector3(q.x, y, q.y)));
		r_tile.skyline_trees += on_skyline ? 1 : 0;
	};
	for (int tz = z0; tz <= z1; tz++) {
		for (int tx = x0; tx <= x1; tx++) {
			const Vector2 c(canopy_rect.position.x + (tx + 0.5f) * cs.x, canopy_rect.position.y + (tz + 0.5f) * cs.y);
			const float dc = c.distance_to(p_centre);
			if (dc < p_start - cs.length() || dc > far_trees_range + cs.length()) {
				continue;
			}
			// The cell's k holds its surveyed trees' crowns too (for the ground's far band and the shade rules); they
			// are drawn as themselves below, so the generated trees stand only for the rest.
			const LocalVector<uint32_t> *kc = canopy_known_cells.getptr(int64_t(tz) * canopy_w + tx);
			for (int s = 0; s < S && tile.has_point(c); s++) { // each cell's in one tile
				const FarTreeKind &kind = far_tree_kinds[s];
				const uint8_t kb = canopy_k[(int64_t(tz) * canopy_w + tx) * S + s];
				if (kb == 0 || !kind.valid || kind.radius <= 0.0f) {
					continue;
				}
				float k = kb / 255.0f * CANOPY_K_MAX;
				if (kc) {
					for (const uint32_t ki : *kc) {
						if (canopy_known[ki].species == s) {
							k -= canopy_known[ki].shade / area;
						}
					}
					if (k <= 0.5f / 255.0f * CANOPY_K_MAX) {
						continue; // (the cell's rounding)
					}
				}
				const float n = MIN(k * area / (Math::PI * kind.radius * kind.radius * kind.opacity), 256.0f);
				const int whole = int(n);
				const int count = whole + 1;
				for (int i = 0; i < count; i++) {
					const uint32_t h0 = far_shell_hash(tx, tz, 0x2C1B3C6Du + uint32_t(s) * 0x9E3779B9u + uint32_t(i) * 0x85EBCA6Bu);
					const uint32_t h1 = far_shell_hash(tz, tx, h0);
					if (i == whole && far_shell_unit(h0, 16) >= n - whole) {
						continue;
					}
					const Vector2 q(c.x + (far_shell_unit(h0, 0) - 0.5f) * cs.x, c.y + (far_shell_unit(h1, 0) - 0.5f) * cs.y);
					const float d = q.distance_to(p_centre);
					if (d < kind_start[s] || d > far_trees_range) {
						continue;
					}
					if (stream_setup.known_complete && stream_setup.known_area.has_point(q)) {
						continue; // a cell across the edge of a complete survey: none but its trees stand inside
					}
					// The streamed tail's thinning at d, less what the tail still draws there (_far_keep: it fades over
					// its reach's last quarter, and nothing past the streamed tiles).
					const float tail = kind.d0 * kind.d0 / MAX(d * d, kind.d0 * kind.d0);
					const float drawn = !streaming || _streamed_draws(q, kind.field_species) ? _far_keep(kind.range, kind.reach, d) : 0.0f;
					const float fade = 1.0f - CLAMP((d - fade_from) / MAX(far_trees_range - fade_from, 1.0f), 0.0f, 1.0f);
					const float keep = MAX(tail - drawn, 0.0f) * fade;
					const float sc = Math::lerp(float(kind.scale.x), float(kind.scale.y), far_shell_unit(far_shell_hash(tx + i, tz - i, h1), 0));
					emit(s, q, sc, far_shell_unit(h1, 8), far_shell_unit(h1, 16) < keep, tail, drawn);
				}
			}
			// The cell's surveyed trees (plant_survey), each at its own place and height, from where the streamed form
			// ends.
			if (kc) {
				for (const uint32_t ki : *kc) {
					const CanopyKnown &kr = canopy_known[ki];
					if (kr.species < 0 || kr.species >= S || !tile.has_point(kr.xz)) {
						continue;
					}
					const FarTreeKind &kind = far_tree_kinds[kr.species];
					if (!kind.valid || kind.radius <= 0.0f) {
						continue;
					}
					const float d = kr.xz.distance_to(p_centre);
					if (d < known_start[kr.species] || d > far_trees_range || stream_setup.removed_at(kr.xz, kr.field_species)) {
						continue;
					}
					if (d < known_end[kr.species] && _streamed_draws(kr.xz, kr.field_species)) {
						continue; // Its streamed form still stands here, at full size.
					}
					const float d1 = MAX(2.0f * kind.radius / FAR_KNOWN_ANGLE * known_share, kind.d0);
					const float tail = d1 * d1 / MAX(d * d, d1 * d1);
					const float fade = 1.0f - CLAMP((d - fade_from) / MAX(far_trees_range - fade_from, 1.0f), 0.0f, 1.0f);
					// Its surveyed height: the far tree's top (kind.top at scale 1) at it.
					const float sc = kind.top > 0.0f && kr.height > 0.0f ? kr.height / kind.top : 0.5f * (kind.scale.x + kind.scale.y);
					const uint32_t hk = far_shell_hash(int(Math::floor(kr.xz.x * 8.0f)), int(Math::floor(kr.xz.y * 8.0f)), 0x51ED270Bu);
					emit(kr.species, kr.xz, sc, far_shell_unit(hk, 8), far_shell_unit(far_shell_hash(int(hk), kr.species, hk), 0) < tail * fade, tail, 0.0f);
				}
			}
		}
	}
	for (const LocalVector<Transform3D> &x : xforms) {
		r_tile.trees += x.size();
	}
}

void VegetationField3D::_build_canopy(const PlaceSetup &p_setup, bool p_async) {
	_canopy_wait(); // one build at a time; the newer setup wins
	if (!canopy_map_enabled || !is_inside_tree()) {
		return;
	}
	// Where the trees' own forms end (the farthest canopy species' reach: its range, times far_reach when its thinned
	// tail streams), published so the ground's far forest band (TerrainMaterial3D canopy_far) begins exactly there.
	tree_reach = 0.0f;
	for (uint32_t s = 0; s < p_setup.species.size(); s++) {
		const PlaceSpecies &ps = p_setup.species[s];
		if (ps.sp.is_valid() && ps.sp->get_canopy_radius() > 0.0f && ps.sp->get_canopy_opacity() > 0.0f && !_context_only(ps.sp.ptr())) {
			tree_reach = MAX(tree_reach, ps.reach);
		}
	}
	if (streaming) {
		tree_reach = MIN(tree_reach, stream_radius); // the streamed tiles end there, whatever the tail's reach
	}
	RenderingServer::get_singleton()->global_shader_parameter_set("vegetation_tree_reach", tree_reach);
	CanopyJob *job = memnew(CanopyJob);
	job->t0 = OS::get_singleton()->get_ticks_usec();
	// Crowns without a far colour: a sunlit broadleaf or needle crown from above (linear), as the cover map's.
	const Vector3 broadleaf(0.045f, 0.075f, 0.025f);
	const Vector3 needles(0.025f, 0.045f, 0.022f);
	// Species with surveyed trees (plant_survey) are canopy species even with no pattern of their own (placed from the
	// survey only).
	LocalVector<uint8_t> surveyed;
	surveyed.resize(p_setup.species.size());
	for (uint8_t &v : surveyed) {
		v = 0;
	}
	for (const PlaceSetup::Known &k : p_setup.known) {
		if (k.species >= 0 && k.species < int(surveyed.size())) {
			surveyed[k.species] = 1;
		}
	}
	LocalVector<int> canopy_of; // field species -> canopy species, -1 none
	canopy_of.resize(p_setup.species.size());
	for (int &v : canopy_of) {
		v = -1;
	}
	for (uint32_t s = 0; s < p_setup.species.size(); s++) {
		const PlaceSpecies &ps = p_setup.species[s];
		if (ps.sp.is_null() || ps.sp->get_canopy_radius() <= 0.0f || ps.sp->get_canopy_opacity() <= 0.0f || (ps.pattern.points.is_empty() && !surveyed[s]) || _context_only(ps.sp.ptr())) {
			continue;
		}
		LocalVector<float> table = _crown_k_table(ps, p_setup.tile_size);
		if (table[10] < 0.02f && !surveyed[s]) {
			continue; // crowns too thin to close anything (snags)
		}
		canopy_of[s] = job->species.size();
		CanopySpecies cs;
		cs.preset = int(ps.sp->get_meta(SNAME("preset"), -1));
		cs.conifer = ps.sp->is_canopy_conifer();
		cs.leaf = ps.far_color.a > 0.0f ? Vector3(ps.far_color.r, ps.far_color.g, ps.far_color.b) : (cs.conifer ? needles : broadleaf);
		const Vector2 sr = ps.sp->get_scale_range();
		// Its first mesh's top; without meshes (placement only) the species' "canopy_height" meta, else a forest
		// crown's usual height for its radius (stem and crown about four and a half radii).
		const float top = ps.canopy_top > 0.0f ? ps.canopy_top : float(ps.sp->get_meta(SNAME("canopy_height"), 4.5f * ps.sp->get_canopy_radius()));
		cs.height = top * 0.5f * (sr.x + sr.y);
		job->species.push_back(cs);
		job->sp.push_back(ps.sp);
		job->crown_k.push_back(std::move(table));
	}
	if (job->species.is_empty() || !p_setup.rect.has_area()) {
		memdelete(job);
		_canopy_clear();
		return;
	}
	job->map = p_setup.map;
	job->mask_img = p_setup.mask_img;
	job->mask_rect = p_setup.mask_rect;
	job->exclusions = p_setup.exclusions;
	job->biome_img = p_setup.biome_img;
	job->biome_rect = p_setup.biome_rect;
	job->biome_channel = p_setup.biome_channel;
	job->rect = p_setup.rect;
	// At most 2048 cells a side: a 56 km world at 32 m holds 1750.
	const float cell = MAX(canopy_cell, MAX(job->rect.size.x, job->rect.size.y) / 2048.0f);
	job->w = CLAMP(int(Math::ceil(job->rect.size.x / cell)), 1, 2048);
	job->h = CLAMP(int(Math::ceil(job->rect.size.y / cell)), 1, 2048);
	// Patches and masks smaller than a cell come out as their mean over 2 x 2 points; past 24 m cells one point does.
	job->samples = cell < 24.0f ? 2 : 1;
	job->k.resize(int64_t(job->w) * job->h * job->species.size());
	job->ground.resize(int64_t(job->w) * job->h);
	// The surveyed trees' own crowns, per cell: a crown of radius r and opacity o adds pi r^2 o / A to the cell's k
	// (the Poisson relation the far trees are counted back out with). Its measured crown radius, else the species'
	// at the record's scale.
	{
		const int S = job->species.size();
		const Vector2 csz(job->rect.size.x / job->w, job->rect.size.y / job->h);
		const float cell_area = csz.x * csz.y;
		for (const PlaceSetup::Known &k : p_setup.known) {
			if (k.species < 0 || k.species >= int(canopy_of.size()) || canopy_of[k.species] < 0 || !job->rect.has_point(k.xz) || p_setup.removed_at(k.xz, k.species)) {
				continue;
			}
			const PlaceSpecies &ps = p_setup.species[k.species];
			const int cx = CLAMP(int((k.xz.x - job->rect.position.x) / csz.x), 0, job->w - 1);
			const int cz = CLAMP(int((k.xz.y - job->rect.position.y) / csz.y), 0, job->h - 1);
			if (job->known_k.is_empty()) {
				job->known_k.resize(int64_t(job->w) * job->h * S);
				memset(job->known_k.ptr(), 0, job->known_k.size() * sizeof(float));
			}
			const float r = k.crown > 0.0f ? k.crown : ps.sp->get_canopy_radius() * k.scale;
			const float shade = Math::PI * r * r * ps.sp->get_canopy_opacity();
			job->known_k[(int64_t(cz) * job->w + cx) * S + canopy_of[k.species]] += shade / cell_area;
			CanopyKnown ck;
			ck.xz = k.xz;
			ck.height = k.height;
			ck.shade = shade;
			ck.species = canopy_of[k.species];
			ck.field_species = k.species;
			job->known.push_back(ck);
		}
		// Surveyed crowns stand side by side (a canopy height model is cut into crowns that do not overlap: Silva et al.
		// 2016), so they close the sum of their shares F, where the Poisson relation would close 1 - e^-F of the cell
		// (0.9 of it under crowns would read 0.6). Their k is raised to the one that closes F.
		if (!job->known.is_empty()) {
			LocalVector<float> raise;
			raise.resize(int64_t(job->w) * job->h);
			for (int64_t c = 0; c < int64_t(raise.size()); c++) {
				float share = 0.0f;
				for (int s = 0; s < S; s++) {
					share += job->known_k[c * S + s];
				}
				raise[c] = share > 1e-4f ? -Math::log(1.0f - MIN(share, 0.95f)) / share : 1.0f;
				for (int s = 0; s < S; s++) {
					job->known_k[c * S + s] *= raise[c];
				}
			}
			for (CanopyKnown &ck : job->known) {
				const int cx = CLAMP(int((ck.xz.x - job->rect.position.x) / csz.x), 0, job->w - 1);
				const int cz = CLAMP(int((ck.xz.y - job->rect.position.y) / csz.y), 0, job->h - 1);
				ck.shade *= raise[int64_t(cz) * job->w + cx];
			}
		}
		job->known_area = p_setup.known_area;
		job->known_complete = p_setup.known_complete;
	}
	WorkerThreadPool *wtp = WorkerThreadPool::get_singleton();
	job->group = wtp->add_native_group_task(&VegetationField3D::_canopy_row, job, job->h, -1, true, "VegetationField3D canopy");
	canopy_job = job;
	if (!p_async) {
		_canopy_wait();
	}
}

void VegetationField3D::_canopy_wait() {
	if (!canopy_job) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(canopy_job->group);
	_canopy_finish();
}

void VegetationField3D::_canopy_finish() {
	CanopyJob *job = canopy_job;
	canopy_job = nullptr;
	canopy_species = job->species;
	canopy_sp = job->sp;
	far_tree_kinds_built = false; // a new map: the far trees again
	_free_far_trees();
	canopy_rect = job->rect;
	canopy_w = job->w;
	canopy_h = job->h;
	canopy_k = job->k;
	canopy_ground = job->ground;
	canopy_known = job->known;
	canopy_known_cells.clear();
	for (uint32_t i = 0; i < canopy_known.size(); i++) {
		const Vector2 &p = canopy_known[i].xz;
		const int cx = CLAMP(int((p.x - canopy_rect.position.x) / (canopy_rect.size.x / canopy_w)), 0, canopy_w - 1);
		const int cz = CLAMP(int((p.y - canopy_rect.position.y) / (canopy_rect.size.y / canopy_h)), 0, canopy_h - 1);
		canopy_known_cells[int64_t(cz) * canopy_w + cx].push_back(i);
	}
	canopy_ground_range = Vector2(1e30f, -1e30f);
	for (const float g : canopy_ground) {
		canopy_ground_range.x = MIN(canopy_ground_range.x, g);
		canopy_ground_range.y = MAX(canopy_ground_range.y, g);
	}
	if (OS::get_singleton()->get_environment("VEG_CANOPY_DEBUG") == "1") {
		const int S = canopy_species.size();
		for (int k = 0; k < S; k++) {
			int kmax = 0;
			double kmean = 0.0;
			for (int64_t i = 0; i < int64_t(canopy_w) * canopy_h; i++) {
				kmax = MAX(kmax, int(canopy_k[i * S + k]));
				kmean += canopy_k[i * S + k];
			}
			print_line(vformat("canopy %s: height %.1f k(1) %.2f; cells k max %.2f mean %.3f", job->sp[k]->get_name(), canopy_species[k].height, job->crown_k[k][10], kmax / 255.0f * CANOPY_K_MAX, kmean / (double(canopy_w) * canopy_h) / 255.0 * CANOPY_K_MAX));
		}
	}
	print_verbose(vformat("VegetationField3D: canopy map %dx%d (%d species), %.1f ms of work, ready %.1f ms after the start.", canopy_w, canopy_h, canopy_species.size(), job->row_usec.get() / 1000.0, (OS::get_singleton()->get_ticks_usec() - job->t0) / 1000.0));
	memdelete(job);
	canopy_season_day = -1;
	_canopy_recolor();
}

// The season over the canopy map: each species' leaves and colour read at heights CANOPY_SEASON_STEP apart (the
// season comes earlier or later with height), then each cell's mix of species at its own height.
void VegetationField3D::_canopy_recolor() {
	const int S = canopy_species.size();
	if (S == 0 || canopy_w <= 0) {
		return;
	}
	WorldContracts *wc = WorldContracts::get_singleton();
	const Ref<WorldWeather> weather = wc ? wc->get_weather() : Ref<WorldWeather>();
	const int bands = int((canopy_ground_range.y - canopy_ground_range.x) / CANOPY_SEASON_STEP) + 2;
	LocalVector<float> on;
	LocalVector<Vector3> col;
	LocalVector<Vector3> state;
	on.resize(bands * S);
	col.resize(bands * S);
	state.resize(bands * S);
	canopy_autumn.resize(S);
	// The crowns' twigs when bare, from above (linear): grey brown.
	const Vector3 twigs(0.05f, 0.045f, 0.04f);
	// The generators' own leaf colour, which their autumn colours are measured against.
	const Color leaf_gen = Color(0.16f, 0.3f, 0.08f).srgb_to_linear();
	const Vector2 centre = canopy_rect.get_center();
	for (int b = 0; b < bands; b++) {
		const float h = canopy_ground_range.x + b * CANOPY_SEASON_STEP;
		const Dictionary season = weather.is_valid() ? weather->season_at(Vector3(centre.x, h, centre.y)) : Dictionary();
		if (b == 0) {
			canopy_season_day = int64_t(season.get("day_of_year", -1));
		}
		for (int k = 0; k < S; k++) {
			const CanopySpecies &cs = canopy_species[k];
			float leaves = 1.0f;
			Vector3 c = cs.leaf;
			state[b * S + k] = Vector3(1, 0, 0);
			if (cs.preset >= 0 && !season.is_empty()) {
				const Dictionary ls = TreeGenerator::get_leaf_season(TreeGenerator::Preset(cs.preset), season);
				const float out = ls.get("leaf_out", 1.0f);
				const float autumn = ls.get("autumn", 0.0f);
				const float fallen = ls.get("fallen_fraction", 0.0f);
				const Color ac = Color(ls.get("autumn_color", Color(0.16f, 0.3f, 0.08f))).srgb_to_linear();
				// The turned leaves at the far colour's brightness against the generator's own leaves.
				const float kk = (0.2126f * cs.leaf.x + 0.7152f * cs.leaf.y + 0.0722f * cs.leaf.z) / MAX(leaf_gen.get_luminance(), 1e-4f);
				const Vector3 turned = Vector3(ac.r, ac.g, ac.b) * kk;
				const float blend = fallen >= 1.0f ? 0.0f : CLAMP((autumn - fallen) / (1.0f - fallen), 0.0f, 1.0f);
				leaves = CLAMP(out * (1.0f - fallen), 0.0f, 1.0f);
				c = twigs.lerp(cs.leaf.lerp(turned, blend), leaves);
				state[b * S + k] = Vector3(out, autumn, fallen);
				canopy_autumn[k] = Vector3(ac.r, ac.g, ac.b);
			}
			on[b * S + k] = leaves;
			col[b * S + k] = c;
		}
	}
	canopy_band_color = col;
	canopy_band_leaves = on;
	canopy_band_season = state;
	canopy_bands = bands;
	const int64_t n = int64_t(canopy_w) * canopy_h;
	LocalVector<int> canopy_by_height;
	for (int k = 0; k < S; k++) {
		canopy_by_height.push_back(k);
	}
	for (int a = 1; a < S; a++) {
		for (int b = a; b > 0 && canopy_species[canopy_by_height[b]].height > canopy_species[canopy_by_height[b - 1]].height; b--) {
			SWAP(canopy_by_height[b], canopy_by_height[b - 1]);
		}
	}
	Vector<uint8_t> map_data, color_data;
	map_data.resize(n * 4);
	color_data.resize(n * 4);
	uint8_t *mo = map_data.ptrw();
	uint8_t *co = color_data.ptrw();
	auto u8 = [](float p_v) { return uint8_t(CLAMP(p_v * 255.0f + 0.5f, 0.0f, 255.0f)); };
	for (int64_t i = 0; i < n; i++) {
		const float hb = (canopy_ground[i] - canopy_ground_range.x) / CANOPY_SEASON_STEP;
		const int b0 = CLAMP(int(hb), 0, bands - 1);
		const int b1 = MIN(b0 + 1, bands - 1);
		const float bt = CLAMP(hb - b0, 0.0f, 1.0f);
		// Layers from the tallest down (Beer's law per layer): each species shows where the crowns over it leave
		// gaps, so the colour, conifer share and leaves are the view from above, the understory only in the gaps.
		float ksum = 0.0f, csum = 0.0f, lsum = 0.0f, seen = 0.0f;
		float transmit = 1.0f;
		Vector3 c;
		for (const int k : canopy_by_height) {
			const float kv = canopy_k[i * S + k] / 255.0f * CANOPY_K_MAX;
			if (kv <= 0.0f) {
				continue;
			}
			ksum += kv;
			const float share = transmit * (1.0f - Math::exp(-kv));
			transmit *= Math::exp(-kv);
			seen += share;
			csum += canopy_species[k].conifer ? share : 0.0f;
			lsum += share * Math::lerp(on[b0 * S + k], on[b1 * S + k], bt);
			c += col[b0 * S + k].lerp(col[b1 * S + k], bt) * share;
		}
		const float closure = 1.0f - transmit;
		const float inv = seen > 0.0f ? 1.0f / seen : 0.0f;
		// The canopy's top: the dominant height of forestry (the mean height of the tallest trees), here the crowns
		// from the tallest species down until they close half the ground (or all their k, if less).
		float top = 0.0f;
		{
			const float want = MIN(ksum, 0.69f); // 1 - e^-0.69: half the ground closed
			float got = 0.0f, hk = 0.0f;
			for (const int k : canopy_by_height) {
				if (got >= want) {
					break;
				}
				const float kv = MIN(canopy_k[i * S + k] / 255.0f * CANOPY_K_MAX, want - got);
				got += kv;
				hk += kv * canopy_species[k].height;
			}
			top = got > 0.0f ? hk / got : 0.0f;
		}
		mo[i * 4 + 0] = u8(closure);
		mo[i * 4 + 1] = u8(top / CANOPY_HEIGHT_SCALE);
		mo[i * 4 + 2] = u8(csum * inv);
		mo[i * 4 + 3] = u8(lsum * inv);
		c *= inv;
		co[i * 4 + 0] = cover_srgb8(c.x);
		co[i * 4 + 1] = cover_srgb8(c.y);
		co[i * 4 + 2] = cover_srgb8(c.z);
		co[i * 4 + 3] = u8(closure);
	}
	const Ref<Image> mi = Image::create_from_data(canopy_w, canopy_h, false, Image::FORMAT_RGBA8, map_data);
	const Ref<Image> ci = Image::create_from_data(canopy_w, canopy_h, false, Image::FORMAT_RGBA8, color_data);
	Ref<ImageTexture> mt = canopy_texture;
	Ref<ImageTexture> ct = canopy_color_texture;
	if (mt.is_valid() && ct.is_valid() && mt->get_width() == canopy_w && mt->get_height() == canopy_h) {
		mt->update(mi);
		ct->update(ci);
	} else {
		canopy_texture = ImageTexture::create_from_image(mi);
		canopy_color_texture = ImageTexture::create_from_image(ci);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set("terrain_canopy_map", canopy_texture->get_rid());
	rs->global_shader_parameter_set("terrain_canopy_color", canopy_color_texture->get_rid());
	rs->global_shader_parameter_set("terrain_canopy_rect", Vector4(canopy_rect.position.x, canopy_rect.position.y, canopy_rect.size.x, canopy_rect.size.y));
}

// Every few seconds a new day of the season colours the canopy map again.
void VegetationField3D::_follow_canopy_season(double p_delta) {
	canopy_season_check -= p_delta;
	if (canopy_season_check > 0.0 || canopy_species.is_empty()) {
		return;
	}
	canopy_season_check = 5.0;
	WorldContracts *wc = WorldContracts::get_singleton();
	const Ref<WorldWeather> weather = wc ? wc->get_weather() : Ref<WorldWeather>();
	if (weather.is_null()) {
		return;
	}
	const Vector2 centre = canopy_rect.get_center();
	const int64_t day = int64_t(weather->season_at(Vector3(centre.x, canopy_ground_range.x, centre.y)).get("day_of_year", -1));
	if (day != canopy_season_day) {
		_canopy_recolor();
	}
}

Dictionary VegetationField3D::get_canopy_at(const Vector3 &p_position) const {
	Dictionary d;
	Ref<ImageTexture> mt = canopy_texture;
	if (mt.is_null() || canopy_w <= 0 || !canopy_rect.has_point(Vector2(p_position.x, p_position.z))) {
		return d;
	}
	const Ref<Image> mi = mt->get_image();
	const Ref<Image> ci = Ref<ImageTexture>(canopy_color_texture)->get_image();
	const int x = CLAMP(int((p_position.x - canopy_rect.position.x) / canopy_rect.size.x * canopy_w), 0, canopy_w - 1);
	const int z = CLAMP(int((p_position.z - canopy_rect.position.y) / canopy_rect.size.y * canopy_h), 0, canopy_h - 1);
	const Color m = mi->get_pixel(x, z);
	const Color c = ci->get_pixel(x, z);
	d["closure"] = m.r;
	d["height"] = m.g * CANOPY_HEIGHT_SCALE;
	d["conifer"] = m.b;
	d["leaves"] = m.a;
	d["color"] = Color(c.r, c.g, c.b).srgb_to_linear();
	return d;
}

void VegetationField3D::_canopy_clear() {
	_free_far_trees();
	canopy_sp.clear();
	far_tree_kinds.clear();
	far_tree_kinds_built = false;
	canopy_species.clear();
	canopy_k.clear();
	canopy_ground.clear();
	canopy_known.clear();
	canopy_known_cells.clear();
	canopy_w = canopy_h = 0;
	if (tree_reach > 0.0f) {
		tree_reach = 0.0f;
		RenderingServer::get_singleton()->global_shader_parameter_set("vegetation_tree_reach", 0.0f);
	}
	if (canopy_texture.is_valid()) {
		RenderingServer::get_singleton()->global_shader_parameter_set("terrain_canopy_rect", Vector4());
		canopy_texture.unref();
		canopy_color_texture.unref();
	}
}

void VegetationField3D::set_canopy_map_enabled(bool p_enable) {
	if (canopy_map_enabled == p_enable) {
		return;
	}
	canopy_map_enabled = p_enable;
	if (!p_enable) {
		_canopy_wait();
		_canopy_clear();
	} else if (stream_setup_valid) {
		_build_canopy(stream_setup);
	}
}

void VegetationField3D::_build_cover(const PlaceSetup &p_setup) {
	if (!cover_map_enabled || !is_inside_tree()) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	CoverJob job;
	job.setup = &p_setup;
	// The plants' share carries the far match's darkening (vegetation_far_shade), as vegetation_far()
	// gives it to the same plants nearer: the grass and crowns have their own far colours.
	job.plant_shade = far_shade;
	job.climate_bare = climate_bare;
	cover_shade = far_shade;
	job.rect = p_setup.rect;
	job.w = CLAMP(int(Math::ceil(job.rect.size.x / cover_cell)), 1, 4096);
	job.h = CLAMP(int(Math::ceil(job.rect.size.y / cover_cell)), 1, 4096);
	LocalVector<NodePath> grass_paths;
	if (!cover_grass.is_empty()) {
		grass_paths.push_back(cover_grass);
	}
	for (int i = 0; i < cover_grass_layers.size(); i++) {
		grass_paths.push_back(cover_grass_layers[i]);
	}
	for (const NodePath &gp : grass_paths) {
		GrassField3D *grass = Object::cast_to<GrassField3D>(get_node_or_null(gp));
		if (!grass) {
			continue;
		}
		Ref<PlantSpecies> rules = grass->get_rules();
		if (rules.is_null()) {
			rules.instantiate(); // The grass's default rules: dry land.
		}
		job.grass.push_back(rules);
		job.grass_far.push_back(grass->get_far_color());
		job.grass_nodes.push_back(grass);
		if (job.grass_far.size() == 1) {
			const Color d = grass->get_dry_color().srgb_to_linear() * 0.8f;
			job.cured = Vector3(d.r, d.g, d.b);
			// The dry season by the sward's own dryness (its turf's gate, get_ground_shader_code()).
			job.dry_season = Math::smoothstep(0.3f, 0.7f, grass->get_effective_dryness());
		}
		// The grass measures its far colour from a render a few frames in: the map follows it.
		const Callable on_far = callable_mp(this, &VegetationField3D::_on_grass_far_color);
		if (!grass->is_connected(SNAME("far_color_changed"), on_far)) {
			grass->connect(SNAME("far_color_changed"), on_far);
		}
	}
	// The crowns over each canopy species' own pattern (the tile, wrapped), as _shade_at() sees
	// them: exact for the spacing of a Poisson-disk stand, which covers more ground than crowns
	// dropped at random would (Beer's law alone would need a clumping index, Nilson 1971).
	job.crown_k.resize(p_setup.species.size());
	for (uint32_t s = 0; s < p_setup.species.size(); s++) {
		const PlaceSpecies &ps = p_setup.species[s];
		// Every canopy species, as the canopy map: those with a shade or conifer rule weighed in placement order below.
		if (ps.sp.is_null() || ps.sp->get_canopy_radius() <= 0.0f || ps.sp->get_canopy_opacity() <= 0.0f || ps.pattern.points.is_empty() || _context_only(ps.sp.ptr())) {
			continue;
		}
		job.crown_k[s] = _crown_k_table(ps, p_setup.tile_size);
		if (job.crown_k[s][10] < 0.02f) {
			job.crown_k[s].clear(); // crowns too thin to close anything (snags), as the canopy map
		}
	}
	Vector<uint8_t> data;
	data.resize(job.w * job.h * 4);
	job.out = data.ptrw();
	job.crowns.resize(job.w * job.h * 5);
	WorkerThreadPool *wtp = WorkerThreadPool::get_singleton();
	job.pass = 0;
	wtp->wait_for_group_task_completion(wtp->add_native_group_task(&VegetationField3D::_cover_row, &job, job.h, -1, true, "VegetationField3D cover"));
	// Crowns spread past the trunks they grow on (to the edge of a lake, past a stand's last
	// suitable cell): blur them by the crown radius, which keeps their mean.
	float crown_r = 0.0f;
	for (uint32_t s = 0; s < p_setup.species.size(); s++) {
		if (!job.crown_k[s].is_empty()) {
			const Vector2 sr = p_setup.species[s].sp->get_scale_range();
			crown_r = MAX(crown_r, p_setup.species[s].sp->get_canopy_radius() * (sr.x + sr.y) * 0.5f);
		}
	}
	const int rad = int(Math::round(crown_r / cover_cell));
	if (rad > 0) {
		LocalVector<float> tmp;
		tmp.resize(job.crowns.size());
		for (int pass = 0; pass < 2; pass++) {
			const LocalVector<float> &src = pass == 0 ? job.crowns : tmp;
			LocalVector<float> &dst = pass == 0 ? tmp : job.crowns;
			for (int y = 0; y < job.h; y++) {
				for (int x = 0; x < job.w; x++) {
					float acc[5] = {};
					int n = 0;
					for (int d = -rad; d <= rad; d++) {
						const int xx = pass == 0 ? x + d : x;
						const int yy = pass == 0 ? y : y + d;
						if (xx < 0 || yy < 0 || xx >= job.w || yy >= job.h) {
							continue;
						}
						const float *c = src.ptr() + (int64_t(yy) * job.w + xx) * 5;
						for (int k = 0; k < 5; k++) {
							acc[k] += c[k];
						}
						n++;
					}
					float *o = dst.ptr() + (int64_t(y) * job.w + x) * 5;
					for (int k = 0; k < 5; k++) {
						o[k] = acc[k] / n;
					}
				}
			}
		}
	}
	job.pass = 1;
	wtp->wait_for_group_task_completion(wtp->add_native_group_task(&VegetationField3D::_cover_row, &job, job.h, -1, true, "VegetationField3D cover"));
	// Patches a few metres across still speckle the 4 m texels; the far field only needs their
	// mean, and the terrain samples the map's top level: a 3 x 3 box over premultiplied cover.
	{
		auto lin = [](uint8_t p_v) { return Color(p_v / 255.0f, 0, 0).srgb_to_linear().r; };
		LocalVector<float> pre;
		pre.resize(job.w * job.h * 4);
		for (int i = 0; i < job.w * job.h; i++) {
			const uint8_t *o = job.out + int64_t(i) * 4;
			const float a = o[3] / 255.0f;
			pre[i * 4 + 0] = lin(o[0]) * a;
			pre[i * 4 + 1] = lin(o[1]) * a;
			pre[i * 4 + 2] = lin(o[2]) * a;
			pre[i * 4 + 3] = a;
		}
		for (int y = 0; y < job.h; y++) {
			for (int x = 0; x < job.w; x++) {
				float acc[4] = {};
				int n = 0;
				for (int dy = -1; dy <= 1; dy++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = x + dx;
						const int yy = y + dy;
						if (xx < 0 || yy < 0 || xx >= job.w || yy >= job.h) {
							continue;
						}
						for (int k = 0; k < 4; k++) {
							acc[k] += pre[(yy * job.w + xx) * 4 + k];
						}
						n++;
					}
				}
				const float a = acc[3] / n;
				uint8_t *o = job.out + (int64_t(y) * job.w + x) * 4;
				for (int k = 0; k < 3; k++) {
					o[k] = cover_srgb8(a > 0.0f ? acc[k] / n / a : 0.0f);
				}
				o[3] = uint8_t(CLAMP(a, 0.0f, 1.0f) * 255.0f + 0.5f);
			}
		}
	}
	cover_texture = ImageTexture::create_from_image(Image::create_from_data(job.w, job.h, false, Image::FORMAT_RGBA8, data));
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set("terrain_cover_map", cover_texture->get_rid());
	rs->global_shader_parameter_set("terrain_cover_rect", Vector4(job.rect.position.x, job.rect.position.y, job.rect.size.x, job.rect.size.y));
	print_verbose(vformat("VegetationField3D: cover map %dx%d in %.1f ms.", job.w, job.h, (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0));
}

// A streaming field builds its cover map when it starts streaming; changed after that, the map is
// built again at once (no populate(), which would place the whole world and stop the streaming).
void VegetationField3D::set_cover_map_enabled(bool p_enable) {
	if (cover_map_enabled == p_enable) {
		return;
	}
	cover_map_enabled = p_enable;
	if (stream_setup_valid) {
		_build_cover(stream_setup);
	}
}

void VegetationField3D::set_cover_grass(const NodePath &p_path) {
	cover_grass = p_path;
	if (stream_setup_valid) {
		_build_cover(stream_setup);
	}
}

void VegetationField3D::set_cover_grass_layers(const TypedArray<NodePath> &p_paths) {
	cover_grass_layers = p_paths;
	if (stream_setup_valid) {
		_build_cover(stream_setup);
	}
}

void VegetationField3D::_on_grass_far_color() {
	if (stream_setup_valid) {
		_build_cover(stream_setup);
		return;
	}
	PlaceSetup setup;
	if (_make_setup(setup)) {
		_build_cover(setup);
	}
}

Error VegetationField3D::populate() {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	_clear_generated();
	impostors_traced = is_inside_tree() && _path_traced(); // Cells start with the right mesh.
	draw_blocks_active = _draw_blocks_wanted();
	LocalVector<BlockRef> populate_blocks;
	_follow_quality_density();
	PlaceSetup setup;
	if (!_make_setup(setup)) {
		return ERR_UNCONFIGURED;
	}
	_copy_context(setup);
	// In the editor this holds the main thread (a world's plants, all at once): the dialog shows past half a second.
	const int species_total = setup.species.size();
	WorldProgress progress("vegetation_populate", RTR("Plants"), species_total + 3);
	progress.step(RTR("Cover and canopy"), 0);
	_build_cover(setup);
	_build_canopy(setup);
	const Rect2 rect = setup.rect;
	const Rect2i tiles(Vector2i(int(Math::floor(rect.position.x / tile_size)), int(Math::floor(rect.position.y / tile_size))),
			Vector2i(int(Math::ceil((rect.position.x + rect.size.x) / tile_size)) - int(Math::floor(rect.position.x / tile_size)),
					int(Math::ceil((rect.position.y + rect.size.y) / tile_size)) - int(Math::floor(rect.position.y / tile_size))));
	// A rock_field: its stones over the whole map (the field places it all at once).
	progress.step(RTR("Stones"), 1);
	_rocks_for(setup, rect, true, setup.obstacles);
	LocalVector<TileOut> outs;
	// Placed in slices of a tenth of a second, so the dialog moves species by species (the result is one call's).
	PlaceRun run;
	while (!_place_run(setup, tiles, false, outs, nullptr, run, OS::get_singleton()->get_ticks_usec() + 100000)) {
		progress.step(vformat(RTR("Placing: species %d of %d"), MIN(run.next_species + 1, species_total), species_total), 2 + run.next_species);
	}
	progress.step(RTR("Shade and far colour maps"), 2 + species_total);
	const int species_count = setup.species.size();
	placements.resize(species_count);
	LocalVector<const LocalVector<Crown> *> crown_lists;
	LocalVector<const LocalVector<FarAdd> *> far_lists;
	for (int s = 0; s < species_count; s++) {
		for (const TileOut &t : outs) {
			for (const Vector3 &p : t.species[s].positions) {
				placements[s].push_back(p);
			}
			_commit_species(setup, t, s, generated, 1.0f, &populate_blocks);
		}
	}
	// Placed once: the blocks stay, with their members, for queries (get_instances_near(), the trunks: a slotted node
	// keeps no CPU copy of its records), for the near meshes on demand and for path tracing (_draw_blocks_split()).
	_draw_blocks_flush(&setup);
	if (!draw_blocks.is_empty()) {
		for (KeyValue<Vector4i, DrawBlock> &kv : draw_blocks) {
			for (KeyValue<uint32_t, DrawBlock::Member> &m : kv.value.members) {
				m.value.packed = Vector<float>(); // Written; made again if the block is rebuilt.
			}
		}
		placed_setup.tile_size = setup.tile_size;
		placed_setup.global_xf = setup.global_xf;
		placed_setup.species = setup.species;
		for (PlaceSpecies &ps : placed_setup.species) {
			ps.pattern = Pattern();
		}
		placed_setup_valid = true;
	}
	LocalVector<const LocalVector<Deadwood> *> deadwood_lists;
	for (const TileOut &t : outs) {
		plant_count += t.count;
		for (const Vector3 &v : t.shelter) {
			shelter_static.push_back(v);
		}
		shelter_dirty = true;
		crown_lists.push_back(&t.crowns);
		far_lists.push_back(&t.far);
		deadwood_lists.push_back(&t.deadwood);
	}
	_publish_deadwood(deadwood_lists);
	Maps maps;
	maps.maps_rect = rect;
	maps.far_rect = rect;
	_maps_wants(maps);
	_compute_maps(maps, crown_lists, far_lists);
	_apply_maps(maps);
	// burn_follow: a burn reported after this (a scar placed, a fire) must still reach the plants (_follow_burns).
	set_process_internal(!impostor_cells.is_empty() || !lazy_near.is_empty() || has_near_swap || _far_view_active() || burn_follow);
	_report_stand_disturbances(false);
	// The field's own reports are not a change to follow (else it would populate again for ever).
	if (const WorldStand *own = WorldContracts::stand()) {
		stand_seen = own->get_stand_generation();
	}
	populate_msec = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	emit_signal(SNAME("populated"));
	return OK;
}

// Canopy shade as the share of sky light the crowns stop. Each crown passes 1 - opacity of the
// light under its core (Beer-Lambert through the foliage), thinning to nothing a little past its
// rim, where diffuse sky light still reaches under the edge; overlapping crowns multiply their
// transmission. Plants then take it as a shade rule, the way field botany ranks them by light
// (Ellenberg's L values: bilberry, ferns and mosses in shade, meadow grasses in the open).
// The radius of a stem's foot at the soil line: the farthest point from the axis where the
// surface crosses 2 cm above the ground (the flare and root ridges reach out there; TreeGenerator, trees.md
// 5d), capped at p_cap (the species' footprint) so a shrub's low branches do not count. Measured
// once per mesh and kept on it.
// The crown base height (fire behaviour's CBH, the lowest foliage that carries a fire up into the crown): the 5th
// percentile height of the "leaves" or "needles" surfaces' vertices, so a stray low twig does not set it. A mesh
// without such surfaces: a third of its height.
float VegetationField3D::_crown_base(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays) {
	if (p_mesh.is_null()) {
		return 0.0f;
	}
	static const StringName key = SNAME("_vegetation_crown_base");
	if (p_mesh->has_meta(key)) {
		return p_mesh->get_meta(key);
	}
	TypedArray<Array> flat_arrays;
	const Ref<Mesh> flat = _parts_flat(p_mesh, p_arrays, flat_arrays);
	if (flat.is_valid() && flat != p_mesh) {
		const float flat_base = _crown_base(flat, &flat_arrays);
		p_mesh->set_meta(key, flat_base);
		return flat_base;
	}
	LocalVector<float> ys;
	const ArrayMesh *am = Object::cast_to<ArrayMesh>(p_mesh.ptr());
	for (int si = 0; am && si < am->get_surface_count(); si++) {
		const String name = am->surface_get_name(si);
		if (name != "leaves" && name != "needles") {
			continue;
		}
		const Array arrays = _surface_arrays(p_mesh, si, p_arrays);
		if (arrays.size() <= Mesh::ARRAY_VERTEX) {
			continue;
		}
		const PackedVector3Array v = arrays[Mesh::ARRAY_VERTEX];
		const int step = MAX(1, v.size() / 4096);
		for (int i = 0; i < v.size(); i += step) {
			ys.push_back(v[i].y);
		}
	}
	float base;
	if (ys.is_empty()) {
		base = _rest_aabb(p_mesh).get_end().y / 3.0f;
	} else {
		ys.sort();
		base = MAX(ys[ys.size() / 20], 0.0f);
	}
	p_mesh->set_meta(key, base);
	return base;
}

PackedFloat32Array VegetationField3D::get_crowns_in(const Rect2 &p_rect) const {
	PackedFloat32Array res;
	RWLockRead guard(crown_lock);
	for (const Crown &c : crowns) {
		if (c.xz.x + c.radius < p_rect.position.x || c.xz.y + c.radius < p_rect.position.y || c.xz.x - c.radius > p_rect.get_end().x || c.xz.y - c.radius > p_rect.get_end().y) {
			continue;
		}
		const float rec[7] = { float(c.xz.x), float(c.xz.y), float(c.radius), float(c.top), float(c.base), float(c.conifer), float(c.opacity) };
		for (float f : rec) {
			res.push_back(f);
		}
	}
	return res;
}

float VegetationField3D::_foot_radius(const Ref<Mesh> &p_mesh, float p_cap, const TypedArray<Array> *p_arrays) {
	if (p_mesh.is_null()) {
		return 0.0f;
	}
	static const StringName key = SNAME("_vegetation_foot_radius");
	if (p_mesh->has_meta(key)) {
		return MIN(float(p_mesh->get_meta(key)), p_cap);
	}
	// Where the surface crosses the soil line (2 cm up): every triangle edge that spans it.
	constexpr float soil = 0.02f;
	float r = 0.0f;
	for (int si = 0; si < p_mesh->get_surface_count(); si++) {
		const Array arrays = _surface_arrays(p_mesh, si, p_arrays);
		if (arrays.size() <= Mesh::ARRAY_INDEX) {
			continue;
		}
		const PackedVector3Array v = arrays[Mesh::ARRAY_VERTEX];
		const PackedInt32Array idx = arrays[Mesh::ARRAY_INDEX];
		const int n = idx.is_empty() ? v.size() : idx.size();
		auto vert = [&](int i) { return v[idx.is_empty() ? i : idx[i]]; };
		for (int t = 0; t + 2 < n; t += 3) {
			for (int e = 0; e < 3; e++) {
				const Vector3 a = vert(t + e), b = vert(t + (e + 1) % 3);
				if ((a.y - soil) * (b.y - soil) > 0.0f || a.y == b.y) {
					continue;
				}
				const Vector3 c = a.lerp(b, (soil - a.y) / (b.y - a.y));
				r = MAX(r, Vector2(c.x, c.z).length());
			}
		}
	}
	p_mesh->set_meta(key, r);
	return MIN(r, p_cap);
}

bool VegetationField3D::_in_stem(const Vector2 &p_xz, float p_margin) const {
	RWLockRead guard(crown_lock);
	return stem_in(crown_grid, crowns, p_xz, p_margin, CROWN_CELL);
}

float VegetationField3D::_shade_at(const Vector2 &p_xz, float *r_conifer) const {
	return crown_shade(crown_grid, crowns, max_crown_radius * 1.4f, CROWN_CELL, p_xz, r_conifer);
}

// How much of the grass the field's tall undergrowth shades out at a point (docs/ideas/
// forest-floor.md, "Grass under bracken"): bracken and bramble stands cast a deep shade and bury
// the ground in their litter, so the sward under them thins out (Marrs and Watt 2006 for
// bracken). Not from the placed plants, which stream round the camera and change as it moves, but
// from where the species grow: each one with a sward_shade weighs it by its density there (its
// rules, patches and the canopy's shade, as placement sees them), so a grass tile reads the same
// value whenever it is built. Main thread (it looks up the data map and canopy field nodes).
// The plants' frontal area index for sand blown by the wind (docs/ideas/vegetation.md, "Dune grass"):
// each plant's frontal area spread bilinearly over the 1 m grid's nodes, per square metre: Raupach's
// (1993) lambda, which GroundSurface3D turns into the share of the wind's stress the sand keeps.
void VegetationField3D::_build_shelter() const {
	shelter_grid.clear();
	const float inv = 1.0f / SHELTER_CELL;
	const float per_m2 = inv * inv;
	auto splat = [&](const Vector3 &p_v) {
		const float fx = p_v.x * inv;
		const float fz = p_v.y * inv;
		const int x0 = int(Math::floor(fx));
		const int z0 = int(Math::floor(fz));
		const float tx = fx - x0;
		const float tz = fz - z0;
		const float a = p_v.z * per_m2;
		shelter_grid[Vector2i(x0, z0)] += a * (1.0f - tx) * (1.0f - tz);
		shelter_grid[Vector2i(x0 + 1, z0)] += a * tx * (1.0f - tz);
		shelter_grid[Vector2i(x0, z0 + 1)] += a * (1.0f - tx) * tz;
		shelter_grid[Vector2i(x0 + 1, z0 + 1)] += a * tx * tz;
	};
	for (const Vector3 &v : shelter_static) {
		splat(v);
	}
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		for (const Vector3 &v : kv.value->out.shelter) {
			splat(v);
		}
	}
	shelter_dirty = false;
}

float VegetationField3D::sample_lateral_cover(const Vector3 &p_position) const {
	if (shelter_dirty) {
		_build_shelter();
	}
	if (shelter_grid.is_empty()) {
		return 0.0f;
	}
	const float fx = p_position.x / SHELTER_CELL;
	const float fz = p_position.z / SHELTER_CELL;
	const int x0 = int(Math::floor(fx));
	const int z0 = int(Math::floor(fz));
	const float tx = fx - x0;
	const float tz = fz - z0;
	auto at = [&](int p_x, int p_z) {
		const float *v = shelter_grid.getptr(Vector2i(p_x, p_z));
		return v ? *v : 0.0f;
	};
	const float l = Math::lerp(Math::lerp(at(x0, z0), at(x0 + 1, z0), tx), Math::lerp(at(x0, z0 + 1), at(x0 + 1, z0 + 1), tx), tz);
	return MIN(l, 0.5f); // Past 0.5 the drag partition no longer holds; the sand is still.
}

void VegetationField3D::set_obstacles(const PackedVector4Array &p_obstacles) {
	obstacles = p_obstacles;
	RWLockWrite guard(rock_lock);
	obstacle_grid.build(obstacles);
	_stream_ground_reset(); // Tiles placed from now on read these, not plants placed round the old ones.
}

// The rock field's stones are looked up again (changed after streaming started: the tiles placed from now on read
// them), from the store of another field that read them since the rocks were last placed, if there is one.
void VegetationField3D::set_rock_field(const NodePath &p_path) {
	rock_field = p_path;
	RWLockWrite guard(rock_lock);
	obstacle_grid.rocks.unref();
	_stream_ground_reset(); // As set_obstacles().
}

void VegetationField3D::set_rock_obstacle_min(float p_size) {
	rock_obstacle_min = MAX(p_size, 0.0f);
	set_rock_field(rock_field);
}

void VegetationField3D::set_rock_footprint_max(float p_radius) {
	rock_footprint_max = MAX(p_radius, 0.0f);
}

Object *VegetationField3D::_get_rock_field() const {
	if (rock_field.is_empty() || !is_inside_tree()) {
		return nullptr;
	}
	Node *n = get_node_or_null(rock_field);
	return n && n->has_method(SNAME("get_obstacles")) ? n : nullptr;
}

// The stones of a rock field as the plant fields share them.
Ref<VegetationRocks> VegetationField3D::_rock_store(Object *p_rocks) {
	Ref<VegetationRocks> store = obstacle_grid.rocks;
	if (store.is_null() || !store->reads(p_rocks, rock_obstacle_min)) {
		store = VegetationRocks::for_field(p_rocks, rock_obstacle_min);
		RWLockWrite guard(rock_lock);
		obstacle_grid.rocks = store;
	}
	return store;
}

bool VegetationField3D::_rocks_ready(const PlaceSetup &p_setup, const Rect2 &p_core) {
	Object *rf = _get_rock_field();
	return !rf || _rock_store(rf)->ready(rf, p_core.grow(p_setup.rock_reach + rock_footprint_max));
}

bool VegetationField3D::_rocks_for(const PlaceSetup &p_setup, const Rect2 &p_core, bool p_share, VegetationObstacles &r_grid) {
	Object *rf = _get_rock_field();
	if (!rf) {
		return false;
	}
	// Every stone whose footprint a placement in p_core can reach: its centre within the reach plus the widest footprint.
	const Rect2 want = p_core.grow(p_setup.rock_reach + rock_footprint_max);
	Ref<VegetationRocks> store = _rock_store(rf);
	store->fetch(rf, want);
	if (store->get_max_radius() > rock_footprint_max) {
		WARN_PRINT_ONCE(vformat("VegetationField3D: a stone %.1f m wide at its foot, wider than rock_footprint_max (%.1f m): raise it.", store->get_max_radius(), rock_footprint_max));
	}
	PackedVector4Array near;
	for (int i = 0; i < obstacles.size(); i++) {
		const Vector4 o = obstacles[i];
		if (want.has_point(Vector2(o.x, o.z))) {
			near.push_back(o);
		}
	}
	if (p_share) {
		r_grid.rocks = store;
	} else {
		store->gather(want, near);
	}
	r_grid.build(near);
	return true;
}

void VegetationField3D::set_paths(const Array &p_paths) {
	paths = p_paths;
	path_grid.build(VegetationPaths::merged(paths, world_trails));
}

// Game trails (WorldStand.set_trails, from make_game_trails): worn like the field's own paths.
void VegetationField3D::_read_world_trails() {
	const WorldStand *stand = WorldContracts::stand();
	if (!stand) {
		return;
	}
	trails_seen = stand->get_stand_generation();
	const Array now = stand->get_trails();
	if (now == world_trails) {
		return;
	}
	const Rect2 old_r = VegetationPaths::bounds(world_trails, 4.0f);
	const Rect2 new_r = VegetationPaths::bounds(now, 4.0f);
	world_trails = now.duplicate(true);
	path_grid.build(VegetationPaths::merged(paths, world_trails));
	const Rect2 area = old_r.has_area() ? (new_r.has_area() ? old_r.merge(new_r) : old_r) : new_r;
	if (area.has_area() && (streaming || plant_count > 0)) {
		_on_holes_changed(area); // Placed again where the trails came or went.
	}
}

void VegetationField3D::_follow_trails(double p_delta) {
	trails_check -= p_delta;
	if (trails_check > 0.0) {
		return;
	}
	trails_check = 0.5;
	const WorldStand *stand = WorldContracts::stand();
	if (stand && stand->get_stand_generation() != trails_seen) {
		_read_world_trails();
	}
}

void VegetationField3D::set_stone_tops(const PackedVector4Array &p_tops) {
	stone_tops = p_tops;
	_build_stone_tops();
}

void VegetationField3D::set_stone_top_normals(const PackedVector3Array &p_normals) {
	stone_top_normals = p_normals;
	_build_stone_tops();
}

void VegetationField3D::_build_stone_tops() {
	stone_top_grid.build(stone_tops);
	// The grid drops empty caps: keep the normals in step with the caps it kept.
	stone_top_grid_normals.clear();
	if (stone_top_normals.size() == stone_tops.size()) {
		for (int i = 0; i < stone_tops.size(); i++) {
			if (stone_tops[i].w > 0.0f) {
				const Vector3 n = stone_top_normals[i];
				stone_top_grid_normals.push_back(n.length_squared() > 1e-8f ? n.normalized() : Vector3());
			}
		}
	}
}

float VegetationField3D::get_sward_shade_at(const Vector3 &p_global_position) const {
	return sward_at(p_global_position, nullptr);
}

Color VegetationField3D::get_sward_litter_at(const Vector3 &p_global_position) const {
	Color litter;
	sward_at(p_global_position, &litter);
	return litter;
}

// The undergrowth's shade on the sward at a point and, if asked, its litter on the ground there:
// the species' litter colours weighed by how much each covers, the cover adding as transmissions.
void VegetationField3D::sward_begin(SwardRead &r_read) const {
	r_read.species.clear();
	r_read.site_read = false;
	if (biome.is_null()) {
		return;
	}
	const TypedArray<PlantSpecies> species = biome->get_species();
	for (int i = 0; i < species.size(); i++) {
		const PlantSpecies *sp = Object::cast_to<PlantSpecies>(species[i]);
		if (sp && sp->get_density() > 0.0f && (sp->get_sward_shade() > 0.0f || sp->get_litter_color().a > 0.0f)) {
			r_read.species.push_back(sp);
		}
	}
}

float VegetationField3D::sward_at(const Vector3 &p_global_position, Color *r_litter, const SwardRead *p_read) const {
	if (r_litter) {
		*r_litter = Color(0, 0, 0, 0);
	}
	if (biome.is_null() || !is_inside_tree()) {
		return 0.0f;
	}
	const TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	if (!map || !map->is_baked()) {
		return 0.0f;
	}
	const VegetationField3D *other = canopy_field.is_empty() ? nullptr : Object::cast_to<VegetationField3D>(get_node_or_null(canopy_field));
	SwardRead own_read;
	if (!p_read) {
		sward_begin(own_read);
		p_read = &own_read;
	}
	return _sward_point(map, other != this ? other : nullptr, p_global_position, r_litter, *p_read, nullptr, 0);
}

void VegetationField3D::sward_grid_begin(const Vector3 &p_origin, float p_step, int p_side, SwardGrid &r_grid) const {
	r_grid.field = this;
	r_grid.origin = p_origin;
	r_grid.step = p_step;
	r_grid.side = p_side;
	const TerrainDataMap3D *map = biome.is_null() || !is_inside_tree() ? nullptr : Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	r_grid.map = map && map->is_baked() ? map : nullptr;
	if (!r_grid.map) {
		return;
	}
	const VegetationField3D *other = canopy_field.is_empty() ? nullptr : Object::cast_to<VegetationField3D>(get_node_or_null(canopy_field));
	r_grid.canopy = other != this ? other : nullptr;
	sward_begin(r_grid.read);
	r_grid.rules = 5381;
	for (const PlantSpecies *sp : r_grid.read.species) {
		// Whether it shades the sward at all decides if it is weighed; by how much, and its density, are read each time.
		r_grid.rules = sp->hash_site_rules(hash_djb2_one_64(sp->get_sward_shade() > 0.0f, r_grid.rules));
		r_grid.held.push_back(Ref<PlantSpecies>(const_cast<PlantSpecies *>(sp)));
	}
}

void VegetationField3D::sward_grid_run(SwardGrid &r_grid, LocalVector<float> &r_shade) const {
	const int side = r_grid.side;
	const uint32_t count = uint32_t(side * side);
	r_shade.resize(count);
	const TerrainDataMap3D *map = r_grid.map;
	if (!map) {
		for (float &v : r_shade) {
			v = 0.0f;
		}
		return;
	}
	const SwardRead &read = r_grid.read;
	VegetationSwardGround &ground = r_grid.ground;
	const auto point = [&](uint32_t p_i) {
		return r_grid.origin + Vector3(int(p_i) % side * r_grid.step, 0.0f, int(p_i) / side * r_grid.step);
	};
	r_grid.known = ground.bake == map->get_bake_count() && ground.map == map->get_instance_id() && ground.rules == r_grid.rules && ground.first.size() == read.species.size() && ground.origin == r_grid.origin && ground.step == r_grid.step && ground.side == side;
	if (!r_grid.known) {
		ground.bake = map->get_bake_count();
		ground.map = map->get_instance_id();
		ground.rules = r_grid.rules;
		ground.origin = r_grid.origin;
		ground.step = r_grid.step;
		ground.side = side;
		ground.first.resize(read.species.size());
		LocalVector<PlantSpecies::Site> sites;
		sites.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			PlantSpecies::read_site(map, point(i), sites[i]);
		}
		LocalVector<float> suits; // Then copied, so the kept array holds no more than it needs.
		for (uint32_t s = 0; s < read.species.size(); s++) {
			const uint32_t first = suits.size();
			bool any = false;
			if (read.species[s]->get_sward_shade() > 0.0f) {
				suits.resize(first + count);
				for (uint32_t i = 0; i < count; i++) {
					suits[first + i] = read.species[s]->get_site_suitability(sites[i]);
					any = any || suits[first + i] > 0.0f;
				}
			}
			if (!any) {
				suits.resize(first);
			}
			ground.first[s] = any ? int(first) : -1;
		}
		ground.suits.reset();
		ground.suits.resize(suits.size());
		for (uint32_t i = 0; i < suits.size(); i++) {
			ground.suits[i] = suits[i];
		}
	}
	RWLockRead guard(context_lock);
	for (uint32_t i = 0; i < count; i++) {
		r_shade[i] = _sward_point(map, r_grid.canopy, point(i), nullptr, read, &ground, i);
	}
}

// sward_at() at one point; p_other: the canopy field, unless it is this one. With p_ground the ground's suitability is
// taken from its point p_point instead of the map.
float VegetationField3D::_sward_point(const TerrainDataMap3D *p_map, const VegetationField3D *p_other, const Vector3 &p_pos, Color *r_litter, const SwardRead &p_read, const VegetationSwardGround *p_ground, uint32_t p_point) const {
	// An uprooted tree's root pit is bare soil: no sward (GrassField3D.undergrowth_field).
	const Vector2 at(p_pos.x, p_pos.z);
	if (_pit_at(at) || (p_other && p_other->_pit_at(at))) {
		return 1.0f;
	}
	float transmit = 1.0f;
	float bare = 1.0f;
	Color litter_sum(0, 0, 0, 0);
	float shade = -1.0f;
	// Loose sand (the last setup's geology, as placement reads it): only sand plants stand on it, so no
	// undergrowth's shade or litter there. Read once, when a species needs it.
	float sand_keep = -1.0f;
	// Litter on faces past the ground's rock slope slides off, as on the forest floor (soil and sward to 40
	// degrees, rock past 50).
	float slope_keep = -1.0f;
	// The ground's fields are the same for every species: read once.
	PlantSpecies::Site own_site;
	const PlantSpecies::Site *site = p_read.site_read ? &p_read.site : nullptr;
	for (uint32_t s = 0; s < p_read.species.size(); s++) {
		const PlantSpecies *sp = p_read.species[s];
		const float lit = r_litter ? sp->get_litter_color().a : 0.0f;
		if (sp->get_sward_shade() <= 0.0f && lit <= 0.0f) {
			continue;
		}
		float suit;
		if (p_ground) {
			suit = p_ground->first[s] < 0 ? 0.0f : p_ground->suits[p_ground->first[s] + p_point];
		} else {
			if (!site) {
				PlantSpecies::read_site(p_map, p_pos, own_site);
				site = &own_site;
			}
			suit = sp->get_site_suitability(*site);
		}
		float v = sp->get_density() * suit;
		if (v > 0.0f && _context_only(sp)) {
			// Edge brambles, clearing raspberry, burn regrowth: only where their context holds (the last setup's grids).
			v *= _context_weight(sp, Vector2(p_pos.x, p_pos.z));
		}
		if (v > 0.0f && sp->uses_shade()) {
			if (shade < 0.0f) {
				const Vector2 xz(p_pos.x, p_pos.z);
				float own;
				{
					RWLockRead guard(crown_lock);
					own = _shade_at(xz);
				}
				const float os = p_other ? p_other->get_shade_at(p_pos) : 0.0f;
				shade = 1.0f - (1.0f - own) * (1.0f - os);
			}
			v *= sp->rule_weight(PlantSpecies::RULE_SHADE, shade);
		}
		// The sward goes only where the fronds close over it: at a stand's thin margin, where the
		// plants stand apart, grass keeps growing between them and no litter mat forms, so the
		// shade and litter follow the stand's cover, not its density linearly.
		v = Math::smoothstep(0.25f, 0.85f, CLAMP(v, 0.0f, 1.0f));
		if (v > 0.0f && context_valid && !context.sand.is_empty() && !sp->uses_dune() && !sp->uses_coast() && !sp->uses_sand_mobility() && !sp->uses_water_table()) {
			if (sand_keep < 0.0f) {
				sand_keep = 1.0f - CLAMP((context.sand_at(Vector2(p_pos.x, p_pos.z)) - 0.05f) / 0.25f, 0.0f, 1.0f);
			}
			v *= sand_keep;
		}
		transmit *= 1.0f - sp->get_sward_shade() * v;
		if (lit > 0.0f && v > 0.0f) {
			if (slope_keep < 0.0f) {
				slope_keep = 1.0f - Math::smoothstep(Math::deg_to_rad(40.0f), Math::deg_to_rad(50.0f), p_map->get_slope_at(p_pos));
			}
			const Color lc = sp->get_litter_color();
			const float c = lit * v * slope_keep;
			bare *= 1.0f - c;
			litter_sum += Color(lc.r * c, lc.g * c, lc.b * c, c);
		}
	}
	if (r_litter && litter_sum.a > 0.0f) {
		const float inv = 1.0f / litter_sum.a;
		*r_litter = Color(litter_sum.r * inv, litter_sum.g * inv, litter_sum.b * inv, 1.0f - bare);
	}
	return 1.0f - transmit;
}

float VegetationField3D::get_stand_shade_at(const Vector3 &p_global_position) const {
	RWLockRead guard(crown_lock);
	if (stand_shade.is_empty()) {
		return _shade_at(Vector2(p_global_position.x, p_global_position.z));
	}
	const float fx = (p_global_position.x - stand_rect.position.x) / stand_rect.size.x * stand_size.x - 0.5f;
	const float fy = (p_global_position.z - stand_rect.position.y) / stand_rect.size.y * stand_size.y - 0.5f;
	if (fx < -0.5f || fy < -0.5f || fx > stand_size.x - 0.5f || fy > stand_size.y - 0.5f) {
		return _shade_at(Vector2(p_global_position.x, p_global_position.z));
	}
	const int x0 = CLAMP(int(Math::floor(fx)), 0, stand_size.x - 1);
	const int y0 = CLAMP(int(Math::floor(fy)), 0, stand_size.y - 1);
	const int x1 = MIN(x0 + 1, stand_size.x - 1);
	const int y1 = MIN(y0 + 1, stand_size.y - 1);
	const float tx = CLAMP(fx - x0, 0.0f, 1.0f);
	const float ty = CLAMP(fy - y0, 0.0f, 1.0f);
	const float a = Math::lerp(stand_shade[y0 * stand_size.x + x0], stand_shade[y0 * stand_size.x + x1], tx);
	const float b = Math::lerp(stand_shade[y1 * stand_size.x + x0], stand_shade[y1 * stand_size.x + x1], tx);
	return Math::lerp(a, b, ty);
}

void VegetationField3D::set_forest_floor_enabled(bool p_enabled) {
	forest_floor_enabled = p_enabled;
	if (!p_enabled && floor_texture.is_valid() && is_inside_tree()) {
		RenderingServer::get_singleton()->global_shader_parameter_set("forest_floor_rect", Vector4());
		floor_texture.unref();
	}
}

// Scanned floor detail (docs/ideas/scan-textures.md, "Forest floor and moss"): detail only, so the floor keeps its own
// colours. Each scan's linear luminance over its mean, halved into 8 bits (1 at 0.5, room to 2), mipmapped.
static Ref<ImageTexture> _floor_scan_texture(const String &p_path) {
	Ref<Image> img = Image::load_from_file(p_path);
	if (img.is_null() || img->is_empty()) {
		return Ref<ImageTexture>();
	}
	scan_texture_limit(img);
	img->convert(Image::FORMAT_RGB8);
	const int w = img->get_width(), h = img->get_height();
	LocalVector<float> lum;
	lum.resize(w * h);
	double sum = 0.0;
	const uint8_t *src = img->get_data().ptr();
	for (int i = 0; i < w * h; i++) {
		const float r = Math::pow(src[i * 3 + 0] / 255.0f, 2.2f), g = Math::pow(src[i * 3 + 1] / 255.0f, 2.2f), b = Math::pow(src[i * 3 + 2] / 255.0f, 2.2f);
		lum[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
		sum += lum[i];
	}
	const float mean = MAX(float(sum / double(w * h)), 1e-4f);
	PackedByteArray out;
	out.resize(w * h);
	uint8_t *dst = out.ptrw();
	for (int i = 0; i < w * h; i++) {
		dst[i] = uint8_t(CLAMP(Math::round(lum[i] / mean * 0.5f * 255.0f), 0.0f, 255.0f));
	}
	Ref<Image> d = Image::create_from_data(w, h, false, Image::FORMAT_L8, out);
	d->generate_mipmaps();
	return ImageTexture::create_from_image(d);
}

static Ref<ImageTexture> floor_scan_held[3];

void VegetationField3D::free_floor_scans() {
	for (Ref<ImageTexture> &t : floor_scan_held) {
		t.unref();
	}
}

int VegetationField3D::load_floor_scans(const String &p_dir) {
	const String cfg_path = p_dir.path_join("floor_scans.cfg");
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!DirAccess::dir_exists_absolute(p_dir) || cfg->load(cfg_path) != OK) {
		WARN_PRINT(vformat("VegetationField3D: no floor scans at '%s' (fetch the art first): the forest floor and moss draw without scanned detail.", cfg_path));
		rs->global_shader_parameter_set("forest_scan_tile", Vector4());
		return 0;
	}
	const char *slots[3] = { "leaves", "needles", "moss" };
	Vector4 tile;
	int n = 0;
	for (int i = 0; i < 3; i++) {
		if (!cfg->has_section(slots[i])) {
			continue;
		}
		const String scan = cfg->get_value(slots[i], "scan", "");
		const Ref<ImageTexture> t = _floor_scan_texture(p_dir.path_join(scan).path_join(scan + "_albedo.jpg"));
		if (t.is_null()) {
			WARN_PRINT(vformat("VegetationField3D: floor scan '%s' for [%s] not found under %s.", scan, slots[i], p_dir));
			continue;
		}
		floor_scan_held[i] = t; // The globals hold only the RID.
		rs->global_shader_parameter_set(String("forest_scan_") + slots[i], t->get_rid());
		tile[i] = float(cfg->get_value(slots[i], "tile", 2.0f));
		n++;
	}
	rs->global_shader_parameter_set("forest_scan_tile", tile);
	return n;
}

String VegetationField3D::get_floor_shader_code() {
	return R"(
// VegetationField3D forest floor, for terrain shaders (docs/ideas/forest-floor.md). Under a closed
// canopy only 1 to 5% of daylight reaches the ground and the floor is a continuous litter layer
// 2 to 10 cm deep (Gilliam 2007): fallen leaves under broadleaves, needles over feather moss
// under conifers. Litter is the ground's own material here (the litter-material recipe of
// forest games: a floor material matching the canopy, 3D litter and plants on top near the
// camera), so no soil shows between plants. Leaves are a stochastic sprite layer: jittered
// cells, one leaf per cell at a random turn and size, overlapping their neighbours, two layers;
// needles the same with thin strokes. Each layer fades to its mean colour once a pixel covers
// its detail, so it neither aliases nor costs anything far away.
global uniform sampler2D forest_floor_map : hint_default_black, filter_linear;
global uniform vec4 forest_floor_rect; // xy: corner, zw: size; z 0 = no forest.
// Scanned detail (VegetationField3D.load_floor_scans): luminance over its mean, halved; forest_scan_tile the metres
// one repeat covers for the leaves (x), needles (y) and moss (z), 0 where none is loaded.
global uniform sampler2D forest_scan_leaves : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D forest_scan_needles : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D forest_scan_moss : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform vec4 forest_scan_tile;

vec2 ff_hash2(vec2 p) {
	p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
	return fract(sin(p) * 43758.5453);
}

float ff_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(ff_hash2(i).x, ff_hash2(i + vec2(1.0, 0.0)).x, f.x), mix(ff_hash2(i + vec2(0.0, 1.0)).x, ff_hash2(i + vec2(1.0, 1.0)).x, f.x), f.y);
}

// Closure (x) and conifer share (y) at a point; zero outside the map.
vec2 forest_floor_at(vec3 world_pos) {
	if (forest_floor_rect.z <= 0.0) {
		return vec2(0.0);
	}
	vec2 uv = (world_pos.xz - forest_floor_rect.xy) / forest_floor_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return vec2(0.0);
	}
	return textureLod(forest_floor_map, uv, 0.0).rg;
}

// Fallen leaves of one layer, cell size s metres. rgb: colour, a: cover.
vec4 ff_leaf_layer(vec2 xz, float s, float seed) {
	vec2 p = xz / s + seed;
	vec2 cell = floor(p);
	float best = -1.0;
	vec4 col = vec4(0.0);
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			vec2 c = cell + vec2(float(i), float(j));
			vec2 h = ff_hash2(c);
			vec2 h2 = ff_hash2(c + 17.31);
			vec2 centre = c + 0.15 + 0.7 * h;
			float ang = h.y * 6.2832;
			vec2 dir = vec2(cos(ang), sin(ang));
			vec2 q = p - centre;
			float len = 0.55 + 0.4 * h2.x; // Half length, in cells.
			float u = dot(q, dir) / len;
			float v = dot(q, vec2(-dir.y, dir.x)) / (len * 0.6);
			// Ovate, pointed at the tip, curled leaves read narrower.
			float wdt = (1.0 - u * u) * (1.0 - 0.35 * u) * (0.7 + 0.3 * h2.y);
			float inside = wdt - v * v;
			if (inside > 0.0 && h2.y > best) {
				best = h2.y;
				// Beech and oak litter: orange-brown fresh, dark brown decaying, pale and grey-brown bleached.
				float k = fract(h.x * 7.13 + h2.x * 3.7);
				vec3 c0 = k < 0.55 ? vec3(0.24, 0.115, 0.045) : (k < 0.8 ? vec3(0.15, 0.08, 0.037) : (k < 0.92 ? vec3(0.3, 0.19, 0.1) : vec3(0.15, 0.12, 0.085)));
				c0 *= 0.85 + 0.3 * ff_noise(q * 3.0 + c);
				// Midrib and veins catch the light; the rim curls up and shades the leaf below.
				float vein = 1.0 + 0.25 * (1.0 - smoothstep(0.0, 0.06, abs(v))) * step(-0.9, u);
				float rim = 0.7 + 0.3 * smoothstep(0.0, 0.25, inside);
				col = vec4(c0 * vein * rim, 1.0);
			}
		}
	}
	return col;
}

// Fallen needles, cell size s: two strokes per cell over the duff.
vec4 ff_needle_layer(vec2 xz, float s, float seed) {
	vec2 p = xz / s + seed;
	vec2 cell = floor(p);
	vec4 col = vec4(0.0);
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			vec2 c = cell + vec2(float(i), float(j));
			for (int n = 0; n < 2; n++) {
				vec2 h = ff_hash2(c + float(n) * 31.7);
				vec2 h2 = ff_hash2(c + float(n) * 31.7 + 5.1);
				vec2 q = p - (c + h);
				float ang = h2.x * 6.2832;
				vec2 dir = vec2(cos(ang), sin(ang));
				float u = dot(q, dir);
				float v = dot(q, vec2(-dir.y, dir.x));
				float half_len = 0.8 + 0.6 * h2.y;
				if (abs(u) < half_len && abs(v) < 0.08) {
					float k = fract(h.x * 5.3 + h2.y * 2.1);
					vec3 c0 = k < 0.5 ? vec3(0.27, 0.12, 0.04) : (k < 0.8 ? vec3(0.16, 0.09, 0.045) : vec3(0.34, 0.25, 0.14));
					col = vec4(c0 * (0.8 + 0.2 * (1.0 - abs(v) / 0.08)), 1.0);
				}
			}
		}
	}
	return col;
}

// A litter layer, faded to its mean where a pixel covers its detail (the layer's own mip).
vec3 ff_layer_blend(vec3 under, vec4 layer, vec3 mean, float cover, float fine) {
	return mix(mix(under, layer.rgb, layer.a), mix(under, mean, cover), fine);
}

// A scan's detail at p (1 its mean), two placements turned against each other and blended by a slow mask, so one
// tile's features do not line up into a grid over tens of metres (after the terrain's two-scan patches). 1 when the
// scan is not loaded.
float ff_scan(sampler2D t, float tile, vec2 xz, float mask) {
	if (tile <= 0.0) {
		return 1.0;
	}
	vec2 a = xz / tile;
	vec2 b = mat2(vec2(0.6, 0.8), vec2(-0.8, 0.6)) * (xz / tile) + vec2(0.37, 0.71);
	float w = smoothstep(0.35, 0.65, mask);
	return 2.0 * mix(texture(t, a).r, texture(t, b).r, w);
}

// The floor colour at a point under the canopy: conifer 0 broadleaf, 1 needle.
vec3 forest_litter(vec3 world_pos, float conifer, float footprint) {
	vec2 xz = world_pos.xz;
	// Humus showing through, dark and fibrous.
	vec3 c = vec3(0.05, 0.034, 0.02) * (0.8 + 0.4 * ff_noise(xz * 2.3));
	// Mixed stands are a patchwork of the two litters, not their average.
	float needle = smoothstep(-0.12, 0.12, conifer - (0.25 + 0.5 * ff_noise(xz * 0.35 + 3.0)));
	if (needle < 0.999) {
		vec3 leaves = c;
		vec3 mean = vec3(0.2, 0.1, 0.045);
		float f0 = smoothstep(0.03, 0.1, footprint);
		float f1 = smoothstep(0.022, 0.075, footprint);
		leaves = ff_layer_blend(leaves, f0 < 1.0 ? ff_leaf_layer(xz, 0.06, 0.0) : vec4(0.0), mean, 0.85, f0);
		leaves = ff_layer_blend(leaves, f1 < 1.0 ? ff_leaf_layer(xz, 0.045, 41.0) : vec4(0.0), mean, 0.6, f1);
		// The scanned leaf mat (forest_scan_leaves): the fine litter between the drawn leaves, and the leaf-scale
		// detail once those fade to their mean.
		float pm = ff_noise(xz * 0.07 + 11.0);
		leaves *= mix(1.0, ff_scan(forest_scan_leaves, forest_scan_tile.x, xz, pm), mix(0.6, 1.0, f1));
		// Patches of darker, wetter, older litter.
		leaves *= 0.75 + 0.45 * ff_noise(xz * 0.8);
		// The same scan seven times larger (after the terrain's macro scan): metre-scale drifts of damp and dry leaves
		// past the 3D litter, where the floor otherwise reads as one even carpet.
		leaves *= mix(1.0, ff_scan(forest_scan_leaves, forest_scan_tile.x * 7.0, xz + 3.1, 1.0 - pm), 0.55);
		c = mix(c, leaves, 1.0 - needle);
	}
	if (needle > 0.001) {
		// Older needles, half decayed, under the fresh ones.
		vec3 duff = vec3(0.11, 0.06, 0.028) * (0.8 + 0.4 * ff_noise(xz * 5.0 + 2.0));
		float f = smoothstep(0.01, 0.03, footprint);
		duff = ff_layer_blend(duff, f < 1.0 ? ff_needle_layer(xz, 0.025, 7.0) : vec4(0.0), vec3(0.17, 0.085, 0.035), 0.75, f);
		duff = ff_layer_blend(duff, f < 1.0 ? ff_needle_layer(xz, 0.019, 23.0) : vec4(0.0), vec3(0.17, 0.085, 0.035), 0.6, f);
		// The scanned needle duff (forest_scan_needles), as the leaves.
		duff *= mix(1.0, ff_scan(forest_scan_needles, forest_scan_tile.y, xz, ff_noise(xz * 0.07 + 23.0)), mix(0.6, 1.0, f));
		duff *= 0.8 + 0.35 * ff_noise(xz * 1.1 + 9.0);
		duff *= mix(1.0, ff_scan(forest_scan_needles, forest_scan_tile.y * 7.0, xz + 5.3, ff_noise(xz * 0.05 + 41.0)), 0.55);
		// Feather moss carpets under spruce and pine, in drifts.
		float moss = smoothstep(0.38, 0.62, ff_noise(xz * 0.45 + 17.0) * 0.7 + ff_noise(xz * 2.7) * 0.3);
		vec3 moss_c = vec3(0.13, 0.19, 0.035) * (0.85 + 0.3 * ff_noise(xz * 4.0 + 5.0));
		// The scanned moss's shoots (forest_scan_moss), else the noise it had.
		moss_c *= forest_scan_tile.z > 0.0 ? ff_scan(forest_scan_moss, forest_scan_tile.z, xz, ff_noise(xz * 0.09 + 31.0)) : 0.7 + 0.5 * ff_noise(xz * 23.0);
		duff = mix(duff, moss_c, moss * 0.85);
		c = mix(c, duff, needle);
	}
	return c;
}

global uniform sampler2D vegetation_far_map : hint_default_black, filter_linear; // sqrt of premultiplied linear colour, cover.
global uniform vec4 vegetation_far_rect; // z 0: no plants published.
global uniform float vegetation_far_range;
global uniform float vegetation_far_shade;

// The share of plants the plant shader still draws at a distance from the camera, as a share of
// the range (PlantGenerator's thinning): 1 to 35% of the range, 0 at the range.
float vegetation_keep(float d, float range) {
	return clamp((range - d) / (range * 0.65), 0.0, 1.0);
}

// Ground albedo with the placed plants' colour over it where they have been thinned away. Call it
// after grass_ground() with CAMERA_POSITION_WORLD.
vec3 vegetation_far(vec3 world_pos, vec3 albedo, vec3 camera_pos) {
	if (vegetation_far_rect.z <= 0.0 || vegetation_far_range <= 0.0) {
		return albedo;
	}
	vec2 uv = (world_pos.xz - vegetation_far_rect.xy) / vegetation_far_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return albedo;
	}
	float gone = 1.0 - vegetation_keep(length(world_pos - camera_pos), vegetation_far_range);
	if (gone <= 0.0) {
		return albedo;
	}
	vec4 f = textureLod(vegetation_far_map, uv, 0.0);
	// vegetation_far_shade: the darkening plants give the ground they stand on within their range
	// (their shadows and shaded sides), measured on screen (VegetationField3D.far_match_view).
	float shade = mix(1.0, vegetation_far_shade, f.a * gone);
	return (albedo * (1.0 - f.a * gone) + f.rgb * f.rgb * gone) * shade;
}

// Ground albedo with the forest floor over it, where the canopy closes.
vec3 forest_floor(vec3 world_pos, vec3 albedo) {
	vec2 f = forest_floor_at(world_pos);
	// Litter blows a little past the crowns and thins out where light reaches the ground.
	// Ragged, patchy edge: two octaves of noise, so the mat breaks into drifts as it thins.
	float n = ff_noise(world_pos.xz * 0.6) * 0.65 + ff_noise(world_pos.xz * 2.3 + 5.1) * 0.35;
	float cover = smoothstep(0.15, 0.6, f.x + 0.3 * (n - 0.5));
	if (cover <= 0.0) {
		return albedo;
	}
	vec2 fw = fwidth(world_pos.xz);
	float footprint = max(fw.x, fw.y);
	return mix(albedo, forest_litter(world_pos, f.y, footprint), cover);
}
)";
}

Array VegetationField3D::get_crowns_near(const Vector3 &p_position, float p_radius) const {
	Array out;
	RWLockRead guard(crown_lock);
	const Vector2 c(p_position.x, p_position.z);
	const float reach = p_radius + max_crown_radius;
	const int x0 = int(Math::floor((c.x - reach) / CROWN_CELL)), x1 = int(Math::floor((c.x + reach) / CROWN_CELL));
	const int z0 = int(Math::floor((c.y - reach) / CROWN_CELL)), z1 = int(Math::floor((c.y + reach) / CROWN_CELL));
	const TypedArray<PlantSpecies> list = biome.is_valid() ? biome->get_species() : TypedArray<PlantSpecies>();
	for (int gz = z0; gz <= z1; gz++) {
		for (int gx = x0; gx <= x1; gx++) {
			const LocalVector<int> *cell = crown_grid.getptr(Vector2i(gx, gz));
			if (!cell) {
				continue;
			}
			for (int idx : *cell) {
				const Crown &cr = crowns[idx];
				if (cr.xz.distance_to(c) > p_radius + cr.radius) {
					continue;
				}
				Dictionary d;
				d["position"] = Vector3(cr.xz.x, cr.y, cr.xz.y);
				float height = cr.top;
				float base = cr.base > 0.0f ? cr.base : cr.top * 0.35f;
				Variant preset = -1;
				if (cr.species >= 0 && cr.species < list.size()) {
					const Ref<PlantSpecies> sp = list[cr.species];
					if (sp.is_valid()) {
						if (sp->has_meta("preset")) {
							preset = sp->get_meta("preset");
						}
						if (sp->has_meta("plant_preset")) {
							d["plant_preset"] = sp->get_meta("plant_preset");
						}
						const TypedArray<Mesh> meshes = sp->get_meshes();
						const Ref<Mesh> m = meshes.is_empty() ? Ref<Mesh>() : Ref<Mesh>(meshes[0]);
						if (m.is_valid() && m->has_meta("crown")) {
							const Vector3 cm = m->get_meta("crown");
							height = cm.x * cr.scale;
							base = cm.y * cr.scale;
						}
					}
				}
				d["preset"] = preset;
				d["height"] = height;
				d["crown_base"] = base;
				d["crown_radius"] = cr.radius;
				d["conifer"] = cr.conifer > 0.5f;
				out.push_back(d);
			}
		}
	}
	return out;
}

float VegetationField3D::get_shade_at(const Vector3 &p_global_position) const {
	RWLockRead guard(crown_lock); // Another field may read this one's crowns from its workers.
	return _shade_at(Vector2(p_global_position.x, p_global_position.z));
}

float VegetationField3D::get_light_at(const Vector3 &p_global_position) const {
	const TerrainDataMap3D *map = data_map.is_empty() || !is_inside_tree() ? nullptr : Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	const float exposure = map && map->is_baked() ? VegetationLight::exposure(map, VegetationLight::sun_mean(map), p_global_position.x, p_global_position.z) : 1.0f;
	return (1.0f - get_shade_at(p_global_position)) * exposure;
}

float VegetationField3D::get_conifer_at(const Vector3 &p_global_position) const {
	RWLockRead guard(crown_lock);
	float conifer = 0.0f;
	_shade_at(Vector2(p_global_position.x, p_global_position.z), &conifer);
	return conifer;
}

// The placed plants over the ground for WorldGround.albedo_at: the far map's colour (stored as the square root of the
// premultiplied linear colour) and cover (a), bilinear; -1 past the map.
Color VegetationField3D::contract_plant_albedo_at(const Vector3 &p_position) const {
	if (far_image.is_null() || far_image_rect.size.x <= 0.0f || far_image_rect.size.y <= 0.0f) {
		return Color(0, 0, 0, -1.0f);
	}
	const Vector2 uv = (Vector2(p_position.x, p_position.z) - far_image_rect.position) / far_image_rect.size;
	if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f) {
		return Color(0, 0, 0, -1.0f);
	}
	const int w = far_image->get_width();
	const int h = far_image->get_height();
	const float fx = CLAMP(uv.x * w - 0.5f, 0.0f, float(w - 1));
	const float fz = CLAMP(uv.y * h - 0.5f, 0.0f, float(h - 1));
	const int x0 = int(fx);
	const int z0 = int(fz);
	const int x1 = MIN(x0 + 1, w - 1);
	const int z1 = MIN(z0 + 1, h - 1);
	const float tx = fx - x0;
	const float tz = fz - z0;
	// Premultiplied colour and cover interpolate; the square roots are undone per texel first.
	auto texel = [&](int p_x, int p_z) {
		const Color t = far_image->get_pixel(p_x, p_z);
		return Color(t.r * t.r, t.g * t.g, t.b * t.b, t.a);
	};
	const Color c = texel(x0, z0).lerp(texel(x1, z0), tx).lerp(texel(x0, z1).lerp(texel(x1, z1), tx), tz);
	if (c.a <= 1e-4f) {
		return Color(0, 0, 0, 0);
	}
	return Color(c.r / c.a, c.g / c.a, c.b / c.a, MIN(c.a, 1.0f));
}

// Leaf drifts (docs/ideas/vegetation.md, "Leaf drifts"). Wind moves fallen leaves along the ground until they lodge:
// in hollows and furrows, and against anything that breaks the flow, trunks, logs and stones, deepest in their lee and
// along their windward foot; ridges, knolls and steep slopes are swept to the soil (Orndorff and Lang 1981, Am. Midl.
// Nat.; Boerner and Kooser 1989, Am. Midl. Nat., litter up to several times deeper in hollows than on ridges; the lee
// of obstacles as for snowdrifts). The terrain term is the ground's depth under its ring at 2.5 and 6 m (a
// relative relief, so it reads the same at any map resolution); the obstacles' term decays over half a metre from
// their side, stronger downwind of them.
float VegetationField3D::_litter_drift(const TerrainDataMap3D *p_map, const VegetationObstacles &p_rocks, const HashMap<Vector2i, LocalVector<int>> &p_crown_grid, const LocalVector<Crown> &p_crowns, const HashMap<Vector2i, LocalVector<int>> &p_log_grid, const LocalVector<Deadwood> &p_logs, const VegetationField3D *p_other, const Vector2 &p_xz, const Vector2 &p_wind) const {
	float d = 1.0f;
	if (p_map) {
		auto hgt = [&](float p_dx, float p_dz) { return p_map->get_height_at(Vector3(p_xz.x + p_dx, 0.0f, p_xz.y + p_dz)); };
		const float h0 = hgt(0.0f, 0.0f);
		const float ring1 = 0.25f * (hgt(2.5f, 0.0f) + hgt(-2.5f, 0.0f) + hgt(0.0f, 2.5f) + hgt(0.0f, -2.5f));
		const float ring2 = 0.25f * (hgt(4.2f, 4.2f) + hgt(-4.2f, 4.2f) + hgt(4.2f, -4.2f) + hgt(-4.2f, -4.2f));
		const float hollow = 0.6f * (ring1 - h0) + 0.4f * (ring2 - h0); // m, positive in a hollow.
		d += 3.5f * CLAMP(hollow, -0.24f, 0.3f);
		// Steep slopes shed their leaves downhill.
		const float slope = p_map->get_slope_at(Vector3(p_xz.x, 0.0f, p_xz.y)); // Radians.
		d *= 1.0f - 0.6f * Math::smoothstep(0.45f, 0.8f, slope);
	}
	// The feet of obstacles: a side factor from the direction away from them (downwind: the lee eddy, deepest).
	float lee = 0.0f;
	auto foot = [&](float p_gap, const Vector2 &p_away, float p_scale) {
		if (p_gap > 1.6f) {
			return;
		}
		const float side = p_wind == Vector2() ? 0.75f : 0.55f + 0.45f * p_away.dot(p_wind);
		lee = MAX(lee, p_scale * side * Math::exp(-MAX(p_gap, 0.0f) / 0.5f));
	};
	if (!p_rocks.is_empty()) {
		Vector2 away;
		const float gap = p_rocks.clearance(p_xz, 1.6f, &away);
		foot(gap, away, 1.0f);
	}
	DeadwoodHit hit;
	bool found = deadwood_nearest(p_log_grid, p_logs, p_xz, 1.6f, DEADWOOD_CELL, hit, 0.05f);
	if (p_other) {
		found = p_other->_deadwood_at(p_xz, 1.6f, hit, 0.05f) || found;
	}
	if (found && hit.side >= 0.0f) {
		foot(hit.side, hit.across, MIN(1.0f, hit.radius / 0.15f));
	}
	if (!p_crowns.is_empty()) {
		const Vector2i gc(int(Math::floor(p_xz.x / CROWN_CELL)), int(Math::floor(p_xz.y / CROWN_CELL)));
		for (int dz = -1; dz <= 1; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				const LocalVector<int> *bucket = p_crown_grid.getptr(gc + Vector2i(dx, dz));
				if (!bucket) {
					continue;
				}
				for (int idx : *bucket) {
					const Crown &cr = p_crowns[idx];
					if (cr.stem <= 0.0f) {
						continue;
					}
					const Vector2 to = p_xz - cr.xz;
					const float len = to.length();
					if (len < cr.stem + 1.6f && len > 1e-4f) {
						foot(len - cr.stem, to / len, MIN(1.0f, cr.stem / 0.25f));
					}
				}
			}
		}
	}
	d += 1.3f * lee;
	return CLAMP(d, 0.15f, 2.5f);
}

float VegetationField3D::get_litter_drift_at(const Vector3 &p_global_position) const {
	RWLockRead guard(crown_lock);
	const Vector2 xz(p_global_position.x, p_global_position.z);
	const VegetationField3D *other = canopy_field.is_empty() ? nullptr : Object::cast_to<VegetationField3D>(get_node_or_null(canopy_field));
	if (other == this) {
		other = nullptr;
	}
	const TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	const Vector2 wind = litter_skew.length_squared() > 1e-8f ? litter_skew.normalized() : Vector2();
	RWLockRead rocks_guard(rock_lock);
	if (obstacle_grid.rocks.is_valid()) {
		RWLockRead store_guard(obstacle_grid.rocks->lock); // The rocks fetched so far, round the placed tiles.
		return _litter_drift(map, obstacle_grid, crown_grid, crowns, deadwood_grid, deadwood, other, xz, wind);
	}
	return _litter_drift(map, obstacle_grid, crown_grid, crowns, deadwood_grid, deadwood, other, xz, wind);
}

float VegetationField3D::get_litter_at(const Vector3 &p_global_position) const {
	RWLockRead guard(crown_lock);
	return crown_litter(crown_grid, crowns, max_crown_radius + 3.0f * LITTER_SPREAD * (1.0f + litter_skew.length()), CROWN_CELL, Vector2(p_global_position.x, p_global_position.z), litter_skew);
}

PackedVector3Array VegetationField3D::get_placements(int p_species) const {
	PackedVector3Array res;
	if (streaming) {
		// The placed tiles around the centre, committed to the scene or not.
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (p_species >= 0 && p_species < int(kv.value->out.species.size())) {
				for (const Vector3 &p : kv.value->out.species[p_species].positions) {
					res.push_back(p);
				}
			}
		}
		return res;
	}
	if (placements.is_empty()) {
		return res; // nothing placed yet (no ground under the field, or before its first build)
	}
	ERR_FAIL_INDEX_V(p_species, int(placements.size()), res);
	for (const Vector3 &p : placements[p_species]) {
		res.push_back(p);
	}
	return res;
}

void VegetationField3D::add_child_notify(Node *p_child) {
	Node3D::add_child_notify(p_child);
	MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(p_child);
	if (!mmi) {
		return;
	}
	const Ref<MultiMesh> mm = mmi->get_multimesh();
	Ref<Mesh> mesh = mm.is_valid() ? mm->get_mesh() : Ref<Mesh>();
	if (mesh.is_valid() && mesh->has_meta(SNAME("impostor_of"))) {
		mesh = mesh->get_meta(SNAME("impostor_of")); // Its cell is given the tree itself where impostors are traced.
	}
	if (mesh.is_null() || mesh->has_meta(SNAME("tree_colliders"))) {
		trunk_cells.push_back(mmi);
	}
}

void VegetationField3D::remove_child_notify(Node *p_child) {
	Node3D::remove_child_notify(p_child);
	if (MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(p_child)) {
		trunk_cells.erase(mmi);
	}
}

// The trunks of the placed trees within p_radius of p_center, for close-up bark (tree_bark_detail): read back from
// the drawn cells, whose meshes carry TreeGenerator's tree_colliders (capsules a, b, radius, bone, mesh-local). Each
// tree once, however many cells or passes draw it. The trunk is the chain of capsules from the first, up to
// p_height metres above its base.
Array VegetationField3D::get_trunks_near(const Vector3 &p_center, float p_radius, float p_height) const {
	Array res;
	HashMap<const Mesh *, Vector2i> species_of; // mesh: species, variant.
	if (biome.is_valid()) {
		for (int s = 0; s < biome->get_species().size(); s++) {
			const Ref<PlantSpecies> sp = biome->get_species()[s];
			if (sp.is_null()) {
				continue;
			}
			const TypedArray<Mesh> ms = sp->get_meshes();
			for (int v = 0; v < ms.size(); v++) {
				const Ref<Mesh> m = ms[v];
				if (m.is_valid()) {
					species_of.insert(m.ptr(), Vector2i(s, v));
				}
			}
		}
	}
	HashSet<Vector3i> seen;
	const float r2 = p_radius * p_radius;
	perf_feature_add(PERF_TRUNK_SEARCHES, 1);
	perf_feature_add(PERF_TRUNK_CELLS_ASKED, trunk_cells.size());
	perf_feature_add(PERF_TRUNK_CELLS_PASSED, get_child_count(true) - int(trunk_cells.size()));
	for (const MultiMeshInstance3D *mmi : trunk_cells) {
		if (mmi->get_multimesh().is_null()) {
			continue;
		}
		const Ref<MultiMesh> mm = mmi->get_multimesh();
		const Ref<Mesh> mesh = mm->get_mesh();
		if (mesh.is_null() || !mesh->has_meta(SNAME("tree_colliders"))) {
			continue;
		}
		const PackedFloat32Array col = mesh->get_meta(SNAME("tree_colliders"));
		if (col.size() < 8) {
			continue;
		}
		const Vector2i *sv = species_of.getptr(mesh.ptr());
		int preset = -1;
		if (sv && biome.is_valid()) {
			const Ref<PlantSpecies> sp = biome->get_species()[sv->x];
			preset = sp.is_valid() ? int(sp->get_meta(SNAME("preset"), -1)) : -1;
		}
		const Transform3D gx = mmi->get_global_transform();
		const bool custom = mm->is_using_custom_data();
		LocalVector<Transform3D> block_xforms;
		LocalVector<Color> block_customs;
		const bool block = _draw_block_records(mmi, block_xforms, block_customs);
		LocalVector<Transform3D> swaying;
		const LocalVector<Transform3D> &records = block ? block_xforms : _cell_transforms(mm, swaying);
		const int visible = block ? -1 : mm->get_visible_instance_count();
		const int count = visible >= 0 ? MIN(visible, int(records.size())) : int(records.size());
		for (int i = 0; i < count; i++) {
			const Transform3D t = gx * records[i];
			if (t.origin.distance_squared_to(p_center) > r2) {
				continue;
			}
			if (t.basis.get_scale().y < 1e-3f) {
				continue; // A tree taken out of the stand (felled, thrown, burnt down): its instance is collapsed.
			}
			const Vector3i key(int(Math::round(t.origin.x * 100.0f)), int(Math::round(t.origin.y * 100.0f)), int(Math::round(t.origin.z * 100.0f)));
			if (seen.has(key)) {
				continue;
			}
			seen.insert(key);
			const float scale = t.basis.get_scale().y;
			Array segments;
			const Vector3 a0(col[0], col[1], col[2]);
			Vector3 prev = a0;
			float r_top = col[6];
			float height = 0.0f;
			for (int k = 0; k + 7 < col.size(); k += 8) {
				const Vector3 a(col[k], col[k + 1], col[k + 2]);
				const Vector3 b(col[k + 3], col[k + 4], col[k + 5]);
				if (k > 0 && a.distance_to(prev) > 1e-3f) {
					break; // The trunk's chain ends where the next capsule starts elsewhere (a branch).
				}
				Array seg;
				seg.push_back(t.xform(a));
				seg.push_back(t.xform(b));
				seg.push_back(col[k + 6] * scale);
				segments.push_back(seg);
				height += a.distance_to(b) * scale;
				r_top = col[k + 6];
				prev = b;
				if ((b.y - a0.y) * scale >= p_height) {
					break;
				}
			}
			const Vector3 b0(col[3], col[4], col[5]);
			Dictionary d;
			d["base"] = t.xform(a0);
			d["up"] = t.basis.xform(b0 - a0).normalized();
			d["height"] = height;
			d["radius_base"] = col[6] * scale;
			d["radius_top"] = r_top * scale;
			d["segments"] = segments;
			d["preset"] = preset;
			d["species"] = sv ? sv->x : -1;
			d["variant"] = sv ? sv->y : -1;
			d["basis"] = t.basis;
			d["custom"] = custom ? (block ? block_customs[i] : _cell_records(mm).customs[i]) : Color();
			// A seed from where it stands: the same tree gives the same number whichever cell draws it.
			d["seed"] = int(hash_murmur3_one_32(uint32_t(key.x), hash_murmur3_one_32(uint32_t(key.z))) & 0x7fffffff);
			res.push_back(d);
		}
	}
	return res;
}

// BERLENGA_SLOW_TICK_MS=N (the tree's slow step trace): a step of this field longer than N ms prints its parts over a
// tenth of that, so a rare long step names its part.
namespace {
struct SlowStep {
	float limit_ms = 0.0f;
	uint64_t start = 0;
	uint64_t last = 0;
	String parts;

	void begin() {
		static const float ms = OS::get_singleton()->get_environment("BERLENGA_SLOW_TICK_MS").to_float();
		limit_ms = ms;
		if (limit_ms > 0.0f) {
			start = last = OS::get_singleton()->get_ticks_usec();
			parts = String();
		}
	}
	void part(const char *p_name) {
		if (limit_ms > 0.0f) {
			const uint64_t now = OS::get_singleton()->get_ticks_usec();
			if (now - last > uint64_t(limit_ms * 100.0f)) {
				parts += vformat(" %s %.1f", p_name, double(now - last) / 1000.0);
			}
			last = now;
		}
	}
	void end(const StringName &p_field) {
		if (limit_ms > 0.0f) {
			part("rest");
			const double ms = double(last - start) / 1000.0;
			if (ms > limit_ms) {
				print_line(vformat("VEGETATION SLOW STEP %s frame %d: %.1f ms:%s", p_field, Engine::get_singleton()->get_process_frames(), ms, parts));
			}
		}
	}
};
} // namespace
static SlowStep slow_step; // The main thread's: fields step one after another.

// Streaming (docs/ideas/vegetation-lod-streaming.md, "Built (2)"): tiles around a centre are placed
// on WorkerThreadPool, nearest first, each over its halo so it comes out exactly as in populate().
// The main thread adds a placed tile's species to the scene within stream_budget_msec a frame,
// only out to each species' visibility range, and frees tiles once they are past the radius.

// A tile is placed in slices of about STREAM_SLICE_USEC (_place_run(), a halo tile at a time), each its own
// low-priority task that queues the next as it ends: other low-priority work (the mist's steps, other fields' tiles)
// takes its turn between them instead of waiting behind a whole tile (up to 2.3 s in the valley). Cooperative time
// slicing of long jobs, as a job system wants them (Gyrling, "Parallelizing the Naughty Dog Engine Using Fibers",
// GDC 2015: keep jobs short so none holds a worker; Unreal's UE::Tasks and Unity's jobs say the same).
//
// A slice belongs to no job: it takes the nearest one waiting (stream_queue). With a chain of slices per job, 32 jobs on
// the 9 threads low-priority work may use advanced side by side and all ended together: 11 s after a camera jump not one
// tile stood (4090, 24 Dec 2026). Each slice waits for the one that queued it, so every task is waited for once; the main thread
// waits for the last (_stream_runners_reap()).
void VegetationField3D::_stream_run(void *p_runner) {
	StreamRunner *runner = static_cast<StreamRunner *>(p_runner);
	VegetationField3D *field = runner->field;
	WorkerThreadPool::TaskID prev;
	{
		MutexLock lock(field->stream_queue_mutex); // Held while this slice was queued: runner->task is stored by now.
		prev = runner->prev_task;
		runner->prev_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	if (prev != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(prev); // Has queued this one and is returning.
	}
	StreamJob *job = nullptr;
	{
		MutexLock lock(field->stream_queue_mutex);
		uint32_t best = 0;
		for (uint32_t i = 0; i < field->stream_queue.size(); i++) {
			if (!job || field->stream_queue[i]->order < job->order) {
				job = field->stream_queue[i];
				best = i;
			}
		}
		if (!job) {
			runner->ended = true; // Under the lock, so a job queued from here on gets a runner of its own.
			return;
		}
		field->stream_queue.remove_at_unordered(best);
	}
	const uint64_t deadline = OS::get_singleton()->get_ticks_usec() + STREAM_SLICE_USEC;
	bool ended = job->cancel.is_set();
	if (!ended) {
		if (!job->run) {
			job->run = memnew(PlaceRun);
			job->run->ground = job->ground;
		}
		ended = field->_place_run(field->stream_setup, job->tiles, true, job->out, job->own_rocks ? &job->rocks : nullptr, *job->run, deadline) || job->cancel.is_set();
	}
	if (ended) {
		// Its grids go here: thousands of small lists, up to 6 ms of a frame when the main thread frees them with the job.
		if (job->run) {
			memdelete(job->run);
			job->run = nullptr;
		}
		job->rocks = VegetationObstacles();
	}
	MutexLock lock(field->stream_queue_mutex);
	if (ended) {
		job->done.set(); // The main thread may free it now.
	} else {
		field->stream_queue.push_back(job);
	}
	if (field->stream_queue.is_empty()) {
		runner->ended = true;
		return;
	}
	runner->prev_task = runner->task;
	runner->task = WorkerThreadPool::get_singleton()->add_native_task(&VegetationField3D::_stream_run, runner, false, "VegetationField3D tile");
}

// A runner for every job, up to one a thread.
void VegetationField3D::_stream_runners_start() {
	MutexLock lock(stream_queue_mutex);
	uint32_t live = 0;
	for (const StreamRunner *runner : stream_runners) {
		live += runner->ended ? 0 : 1;
	}
	const uint32_t most = MIN(stream_jobs.size(), uint32_t(MAX(1, WorkerThreadPool::get_singleton()->get_thread_count())));
	for (; live < most && !stream_queue.is_empty(); live++) {
		StreamRunner *runner = memnew(StreamRunner);
		runner->field = this;
		stream_runners.push_back(runner);
		runner->task = WorkerThreadPool::get_singleton()->add_native_task(&VegetationField3D::_stream_run, runner, false, "VegetationField3D tile");
	}
}

// Frees the runners that found nothing left to do; p_wait: all of them, once no job is left.
void VegetationField3D::_stream_runners_reap(bool p_wait) {
	for (uint32_t i = 0; i < stream_runners.size();) {
		StreamRunner *runner = stream_runners[i];
		bool ended;
		{
			MutexLock lock(stream_queue_mutex);
			ended = runner->ended;
		}
		if (!ended) {
			if (p_wait) {
				OS::get_singleton()->delay_usec(100);
			} else {
				i++;
			}
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(runner->task); // Returning, or has.
		memdelete(runner);
		stream_runners.remove_at_unordered(i);
	}
}

// Ends a job whose tiles are not wanted: at once if it has not begun, else a worker does, which frees its grids.
void VegetationField3D::_stream_job_cancel(StreamJob *p_job) {
	MutexLock lock(stream_queue_mutex);
	p_job->cancel.set();
	if (stream_queue.has(p_job) && !p_job->run) {
		stream_queue.erase(p_job);
		p_job->done.set();
	}
}

// New shared ground for the jobs from here on: the setup, or something the plants read, changed (or no more is placed).
void VegetationField3D::_stream_ground_reset() {
	if (stream_ground) {
		stream_ground_old.push_back(stream_ground);
		stream_ground = nullptr;
	}
	for (uint32_t i = 0; i < stream_ground_old.size();) {
		bool read = false;
		for (const StreamJob *job : stream_jobs) {
			read = read || job->ground == stream_ground_old[i];
		}
		if (read) {
			i++;
			continue;
		}
		memdelete(stream_ground_old[i]);
		stream_ground_old.remove_at_unordered(i);
	}
	if (stream_setup_valid) {
		stream_ground = memnew(StreamGround(stream_setup.species.size()));
	}
}

// Drops the shared ground no tile in reach needs, once the centre has moved on, a species a frame (about 0.1 ms); what a
// job may be reading stays.
void VegetationField3D::_stream_ground_trim(const Vector2 &p_centre) {
	if (!stream_ground || stream_ground->species.is_empty()) {
		return;
	}
	if (stream_ground_trim >= stream_ground->species.size()) {
		if (p_centre.distance_to(stream_ground_trim_at) < STREAM_GROUND_TRIM) {
			return;
		}
		stream_ground_trim = 0;
		stream_ground_trim_at = p_centre;
	}
	const float ts = stream_setup.tile_size;
	const float halo = stream_setup.species[stream_ground_trim].halo + ts;
	StreamGround::Species &gs = *stream_ground->species[stream_ground_trim++];
	MutexLock lock(gs.mutex);
	LocalVector<Vector2i> gone;
	for (const KeyValue<Vector2i, GroundTile *> &kv : gs.tiles) {
		const Rect2 near = Rect2(Vector2(kv.key) * ts, Vector2(ts, ts));
		if (!kv.value || stream_views.margin_xz(near) <= halo + ts * 2.0f) {
			continue;
		}
		bool read = false;
		for (const StreamJob *job : stream_jobs) {
			read = read || Rect2(Vector2(job->tiles.position) * ts, Vector2(job->tiles.size) * ts).grow(halo).intersects(near);
		}
		if (!read) {
			gone.push_back(kv.key);
		}
	}
	for (const Vector2i &tile : gone) {
		stream_ground->erase(gs, tile);
	}
	LocalVector<Vector2> far_banks;
	for (const KeyValue<Vector2, BankEdge> &kv : gs.banks) {
		if (stream_views.margin_xz(Rect2(kv.key, Vector2())) > halo + ts * 2.0f) {
			far_banks.push_back(kv.key);
		}
	}
	for (const Vector2 &at : far_banks) {
		gs.banks.erase(at);
	}
}

// Tiles of one species' ground: placed for all, taken from another job, placed again by one job alone.
Dictionary VegetationField3D::get_stream_ground_stats() const {
	Dictionary d;
	d["placed"] = stream_ground ? stream_ground->placed_count.get() : uint64_t(0);
	d["shared"] = stream_ground ? stream_ground->shared_count.get() : uint64_t(0);
	d["alone"] = stream_ground ? stream_ground->alone_count.get() : uint64_t(0);
	return d;
}

// Skyline trees (trees.md 9c; silhouettes kept in simplification as Luebke and Erikson 1997 and Sander et al. 2000
// keep them): a crown top is on the skyline from the eye when no ground beyond it, along the line of sight, rises
// above that line, and no canopy in front hides it (sampled at doubling distances to 2.5 km on the data map; past its edge the map holds its border).
bool VegetationField3D::_on_skyline(const TerrainDataMap3D *p_map, const Vector3 &p_eye, const Vector3 &p_top, bool p_edge_hides) {
	const Rect2 rect = p_edge_hides ? p_map->get_map_rect() : Rect2();
	const Vector2 dh(p_top.x - p_eye.x, p_top.z - p_eye.z);
	const float dist = dh.length();
	if (dist < 1.0f) {
		return false;
	}
	const Vector2 dir = dh / dist;
	const float slope = (p_top.y - p_eye.y) / dist;
	// Behind first and from far to near: seen from above (the common case) the falling line meets the ground first
	// far out, so most trees leave after one sample; from low on level ground the front test leaves after one.
	for (float s = 2560.0f; s >= 10.0f; s *= 0.5f) {
		const Vector3 q(p_top.x + dir.x * s, 0.0f, p_top.z + dir.y * s);
		if (p_edge_hides && !rect.has_point(Vector2(q.x, q.z))) {
			return false;
		}
		if (p_map->get_height_at(q) > p_top.y + slope * s) {
			return false;
		}
	}
	// In front, a canopy as tall as this tree on the ground between hides it (the nearer crowns are the skyline
	// then): from inside or below a forest on level ground no far tree is kept, so the tail still thins there.
	// Where the ground between is open this keeps fewer than it could, never more.
	const float tall = p_top.y - p_map->get_height_at(Vector3(p_top.x, 0.0f, p_top.z));
	for (float t : { 0.5f, 0.7f, 0.85f, 0.95f }) {
		const Vector3 q(p_eye.x + dh.x * t, 0.0f, p_eye.z + dh.y * t);
		if (p_map->get_height_at(q) + tall > p_eye.y + (p_top.y - p_eye.y) * t + 0.5f) {
			return false;
		}
	}
	return true;
}

Node3D *VegetationField3D::_stream_default_viewer() const {
	if (!stream_target.is_empty()) {
		Node3D *n = Object::cast_to<Node3D>(get_node_or_null(stream_target));
		if (n) {
			return n;
		}
	}
	Camera3D *cam = WorldContracts::get_view_camera(this);
	return cam ? static_cast<Node3D *>(cam) : const_cast<VegetationField3D *>(this);
}

Vector3 VegetationField3D::_stream_centre() const {
	return _stream_default_viewer()->get_global_position();
}

real_t VegetationField3D::_stream_order(const Rect2 &p_rect) const {
	const real_t o = stream_views.order_xz(p_rect);
	return o < Math::INF ? o + (_stream_behind(p_rect) ? real_t(0.5) : real_t(0.0)) : real_t(256.0) + MAX(stream_views.margin_xz(p_rect), real_t(0.0));
}

// Out of the camera's sight, but for what lies within two tiles of it: such ground waits as if it were half the reach
// farther away. Unreal's runtime scattering orders its cells by distance and view direction too (its 5.7 manual, "Using PCG
// Generation Modes").
bool VegetationField3D::_stream_behind(const Rect2 &p_rect) const {
	if (stream_ahead == Vector2()) {
		return false;
	}
	const Vector2 to = p_rect.get_center() - stream_ahead_from;
	const real_t half = p_rect.size.length() * real_t(0.5);
	const real_t len = to.length();
	if (len <= half + 2.0f * stream_setup.tile_size) {
		return false;
	}
	// The rect as a disc: its nearest direction to the view's axis.
	const real_t off = Math::acos(CLAMP(to.dot(stream_ahead) / len, real_t(-1.0), real_t(1.0))) - Math::asin(MIN(half / len, real_t(1.0)));
	return off > stream_ahead_angle;
}

void VegetationField3D::_stream_read_ahead() {
	stream_ahead = Vector2();
	const Camera3D *cam = Object::cast_to<Camera3D>(_stream_default_viewer());
	if (!cam || cam->get_projection() != Camera3D::PROJECTION_PERSPECTIVE || !cam->is_inside_tree()) {
		return;
	}
	const Vector3 f = -cam->get_global_transform().basis.get_column(2).normalized();
	const Vector2 flat(f.x, f.z);
	if (flat.length() < 0.7f) {
		return; // Looks down or up: the ground all round is in sight, or none is.
	}
	const Vector2 view = cam->get_viewport()->get_visible_rect().size;
	const float half = Math::deg_to_rad(cam->get_fov()) * 0.5f;
	const float across = cam->get_keep_aspect_mode() == Camera3D::KEEP_HEIGHT && view.y > 0.0f ? Math::atan(Math::tan(half) * view.x / view.y) : half;
	const Vector3 at = cam->get_global_position();
	stream_ahead_from = Vector2(at.x, at.z);
	stream_ahead = flat.normalized();
	stream_ahead_angle = across / flat.length() + Math::deg_to_rad(10.0f); // Wider on the ground the more it is tilted.
}

Vector3 VegetationField3D::_stream_nearest_eye(const Rect2 &p_rect) const {
	real_t best = Math::INF;
	Vector3 eye = _stream_centre();
	for (const StreamingView &v : stream_views.views) {
		const real_t d = v.distance_xz(p_rect);
		if (d < best) {
			best = d;
			eye = v.from;
		}
	}
	return eye;
}

bool VegetationField3D::StreamTile::shows(int p_species) const {
	for (const TileSpecies &h : held) {
		if (h.species == p_species) {
			return h.committed;
		}
	}
	return false;
}

void VegetationField3D::_stream_free_species(TileSpecies &r_held) {
	for (MultiMeshInstance3D *mmi : r_held.nodes) {
		_lazy_near_drop(mmi);
		const int64_t idx = impostor_cells.find(mmi);
		if (idx >= 0) {
			impostor_cells.remove_at_unordered(idx);
			impostor_meshes.remove_at_unordered(idx); // Same swap: the lists stay paired.
		}
		if (mmi->get_parent()) {
			mmi->get_parent()->remove_child(mmi);
		}
		memdelete(mmi);
	}
	r_held.nodes.clear();
	_draw_blocks_release(r_held.blocks);
	r_held.committed = false;
}

void VegetationField3D::_stream_clear() {
	_canopy_wait();
	_free_far_shell();
	_free_far_trees();
	stream_setup_valid = false; // The maps job's result is dropped.
	_stream_maps_finish();
	for (StreamJob *job : stream_jobs) {
		_stream_job_cancel(job);
	}
	_stream_runners_reap(true); // With no job waiting each ends after its slice, and every job is done.
	for (StreamJob *job : stream_jobs) {
		memdelete(job);
	}
	stream_jobs.clear();
	_stream_ground_reset();
	for (KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		for (TileSpecies &held : kv.value->held) {
			_stream_free_species(held);
		}
		memdelete(kv.value);
	}
	stream_tiles.clear();
	_draw_blocks_clear();
	stream_setup = PlaceSetup();
	stream_setup_valid = false;
	stream_maps_dirty = false;
	stream_maps_wait = 0.0;
	stream_maps_centre = Vector2(1e30f, 1e30f);
	stream_idle = false;
	plant_count = 0;
}

// The ranks a streamed tile's cells hold for a species with a far tail, a tile nearer than it is (so the camera can
// come a tile closer before they are built again), with the plant shader's overlap; 1: all.
static float _stream_rank(float p_range, float p_reach, float p_distance, float p_tile) {
	const float k = VegetationField3D::_far_keep(p_range, p_reach, MAX(p_distance - p_tile, 0.0f)) * 1.12f + 0.02f;
	return k >= 1.0f ? 1.0f : k;
}

void VegetationField3D::_stream_update(double p_delta) {
	if (!stream_setup_valid) {
		TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
		if (biome.is_null() || !map || !map->is_baked()) {
			return; // Waits for the map; baked restarts it.
		}
		if (!_make_setup(stream_setup)) {
			return;
		}
		stream_setup_valid = true;
		_stream_ground_reset();
		impostors_traced = _path_traced();
		_draw_blocks_clear();
		draw_blocks_active = _draw_blocks_wanted();
		_copy_context(stream_setup);
		slow_step.part("setup");
		_build_cover(stream_setup);
		slow_step.part("setup_cover");
		_build_canopy(stream_setup, true);
		slow_step.part("setup_canopy");
	}
	_follow_quality_density();
	slow_step.part("start");
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const uint64_t budget = uint64_t(stream_budget_msec * 1000.0f);
	if (stream_maps_job && stream_maps_job->done.is_set()) {
		_stream_maps_finish();
	}
	slow_step.part("maps_finish");
	const Vector3 c3 = _stream_centre();
	stream_eye = c3;
	stream_eye_valid = true;
	const Vector2 centre(c3.x, c3.z);
	const float ts = stream_setup.tile_size;
	// Tiles are kept within reach of any view (the camera's or a StreamingSource3D's), placed and committed by
	// priority then distance; per species ranges and the skyline's eye go by the nearest view.
	stream_views.read(StreamingSource3D::SYSTEM_VEGETATION, stream_radius, _stream_default_viewer());
	auto tile_rect = [ts](const Vector2i &p_tile) { return Rect2(Vector2(p_tile) * ts, Vector2(ts, ts)); };
	const Rect2 &rect = stream_setup.rect;
	const int species_count = stream_setup.species.size();
	bool busy = false;
	uint32_t why = 0;

	_stream_read_ahead();
	// The view moved: the jobs waiting are ordered from where it is now, and those out of its reach (it jumped) are dropped.
	for (StreamJob *job : stream_jobs) {
		const Rect2 tiles(Vector2(job->tiles.position) * ts, Vector2(job->tiles.size) * ts);
		if (stream_views.margin_xz(tiles) > ts * 1.5f) {
			_stream_job_cancel(job);
		} else {
			MutexLock lock(stream_queue_mutex);
			job->order = _stream_order(tiles);
		}
	}
	_stream_runners_reap(false);

	// Placed tiles back from the workers.
	for (uint32_t i = 0; i < stream_jobs.size();) {
		StreamJob *job = stream_jobs[i];
		if (!job->done.is_set()) {
			i++;
			continue;
		}
		if (job->cancel.is_set()) {
			memdelete(job);
			stream_jobs.remove_at_unordered(i);
			continue;
		}
		for (TileOut &out : job->out) {
			const Vector2i tile = out.tile;
			StreamTile **existing = stream_tiles.getptr(tile);
			StreamTile *old_tile = (existing && (*existing)->stale) ? *existing : nullptr;
			if (stream_views.margin_xz(tile_rect(tile)) <= ts * 1.5f && (!existing || old_tile)) {
				StreamTile *t = memnew(StreamTile);
				t->out = std::move(out);
				const Vector3 nearest_eye = _stream_nearest_eye(tile_rect(tile));
				for (int s = 0; s < species_count; s++) {
					const Ref<PlantSpecies> &sp = stream_setup.species[s].sp;
					bool here = sp.is_valid() && sp->get_canopy_radius() > 0.0f;
					for (const LocalVector<Transform3D> &variant : t->out.species[s].xforms) {
						here = here || !variant.is_empty();
					}
					if (here) {
						TileSpecies held;
						held.species = s;
						held.eye = nearest_eye;
						held.density = quality_density;
						t->held.push_back(held);
					}
				}
				if (old_tile) {
					// A replacement (holes or burn ages changed): what the old tile shows is committed at once and
					// the old instances go in the same frame, so no plant pops out and back in.
					for (TileSpecies &held : t->held) {
						const int s = held.species;
						const TileSpecies *old = nullptr;
						for (const TileSpecies &h : old_tile->held) {
							old = h.species == s ? &h : old;
						}
						if (old && old->committed) {
							_commit_species(stream_setup, t->out, s, held.nodes, old->keep, &held.blocks);
							held.committed = true;
							held.keep = old->keep;
							// In draw blocks the GPU picks each record's LOD: no cells to recut.
							held.cell = held.nodes.is_empty() && !held.blocks.is_empty() ? 0.0f : _heavy_cell(stream_setup.species[s], tile, ts);
						}
					}
					for (TileSpecies &held : old_tile->held) {
						_stream_free_species(held);
					}
					plant_count -= old_tile->out.count;
					if (stream_maps_job) {
						stream_graveyard.push_back(old_tile);
					} else {
						memdelete(old_tile);
					}
					*existing = t;
				} else {
					stream_tiles.insert(tile, t);
				}
				t->flood_key = flood_follow ? _flood_key(tile, ts) : 0;
				t->preview = job->density < 1.0f;
				plant_count += t->out.count;
				stream_maps_dirty = true;
				shelter_dirty = true;
			}
		}
		memdelete(job);
		stream_jobs.remove_at_unordered(i);
	}

	slow_step.part("tiles_landed");

	// Tiles past the radius go; species past their range leave the scene, those within it join,
	// nearest first, while the frame's budget lasts.
	LocalVector<Vector2i> gone;
	// Taking out has half the budget to itself: what is left over goes in the next steps, past its range as it is.
	uint64_t taken_out_usec = 0;
	const auto take_out = [&](TileSpecies &r_held) {
		if (r_held.nodes.is_empty() && r_held.blocks.is_empty()) {
			r_held.committed = false;
			return true;
		}
		if (taken_out_usec > budget / 2) {
			busy = true;
			why |= 1;
			perf_feature_add(PERF_PLANT_KINDS_LEFT_IN, 1);
			return false;
		}
		const uint64_t from = OS::get_singleton()->get_ticks_usec();
		_stream_free_species(r_held);
		taken_out_usec += OS::get_singleton()->get_ticks_usec() - from;
		return true;
	};
	// Ground opened or closed (cave mouths): once no tile is being placed (the workers read the
	// setup), the setup takes the new holes and the tiles near them are placed again.
	// Plants taken away (add_plant_removal): once no tile is being placed, the setup takes the new list and the tiles
	// there are placed again without them.
	if (stream_jobs.is_empty()) {
		// Edit preview (editor-tools.md H): thin while an edit is dragged, then the thinned tiles are placed again in
		// full. Switched only while no tile is being placed, as the workers read the setup.
		if (edit_burst && OS::get_singleton()->get_ticks_usec() - edit_last_usec >= EDIT_QUIET_USEC) {
			edit_burst = false;
		}
		const float want = edit_burst ? EDIT_PREVIEW_DENSITY : 1.0f;
		if (want != stream_setup.preview_density) {
			stream_setup.preview_density = want;
			_stream_ground_reset();
		}
		if (want >= 1.0f) {
			for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
				if (kv.value->preview) {
					kv.value->preview = false;
					kv.value->stale = true; // Placed again in full; the preview shows until then.
				}
			}
		}
	}
	if (removal_dirty.has_area() && stream_jobs.is_empty()) {
		stream_setup.removals = plant_removals;
		const Rect2 near = removal_dirty.grow(stream_setup.max_footprint + 0.5f);
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
		}
		removal_dirty = Rect2();
		_stream_ground_reset();
	}
	if (exclusion_dirty.has_area() && stream_jobs.is_empty()) {
		// Keep-out areas moved (editor-tools.md C): the setup reads them again and the tiles there are placed again.
		stream_setup.exclusions.read(WorldExclusion3D::KIND_PLANTS, get_instance_id());
		const Rect2 near = exclusion_dirty.grow(stream_setup.max_footprint + 0.5f);
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
		}
		exclusion_dirty = Rect2();
		_stream_ground_reset();
	}
	if (mask_dirty.has_area() && stream_jobs.is_empty()) {
		// The density mask was painted (editor-tools.md B): the setup reads it again and the tiles there are placed again.
		stream_setup.mask_img.unref();
		stream_setup.mask_rect = Rect2();
		if (density_mask.is_valid() && density_mask_rect.has_area()) {
			stream_setup.mask_img = density_mask->get_image();
			if (stream_setup.mask_img.is_valid() && stream_setup.mask_img->is_compressed()) {
				stream_setup.mask_img = stream_setup.mask_img->duplicate();
				stream_setup.mask_img->decompress();
			}
			stream_setup.mask_rect = density_mask_rect;
		}
		_read_biome(stream_setup);
		const Rect2 near = mask_dirty.grow(stream_setup.max_footprint + 0.5f);
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
		}
		mask_dirty = Rect2();
		_stream_ground_reset();
	}
	if (holes_dirty.has_area() && stream_jobs.is_empty()) {
		stream_setup.holes.read(VegetationHoles::source_of(stream_setup.map));
		stream_setup.crop_fields = GrassField3D::get_crop_field_mask();
		stream_setup.paths = path_grid; // New game trails come this way too (_read_world_trails()).
		const Rect2 near = holes_dirty.grow(stream_setup.deadwood_reach + stream_setup.max_footprint + OBSTACLE_MARGIN);
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
		}
		holes_dirty = Rect2();
		_stream_ground_reset();
	}
	// Burn ages changed: the grid samples the area again (all of it when it held no burn) and the tiles there are
	// placed again with the new ages, each swapped in when its replacement is ready.
	if (burn_dirty.has_area() && stream_jobs.is_empty()) {
		PlaceSetup &su = stream_setup;
		if (su.burn.is_empty() || burn_dirty.encloses(su.rect)) {
			_read_burn_age(su);
		} else {
			const WorldFire *fire = WorldContracts::fire();
			const float cx = su.burn_rect.size.x / (su.burn_nx - 1);
			const float cz = su.burn_rect.size.y / (su.burn_ny - 1);
			const int x0 = CLAMP(int(Math::floor((burn_dirty.position.x - su.burn_rect.position.x) / cx)) - 1, 0, su.burn_nx - 1);
			const int x1 = CLAMP(int(Math::ceil((burn_dirty.get_end().x - su.burn_rect.position.x) / cx)) + 1, 0, su.burn_nx - 1);
			const int z0 = CLAMP(int(Math::floor((burn_dirty.position.y - su.burn_rect.position.y) / cz)) - 1, 0, su.burn_ny - 1);
			const int z1 = CLAMP(int(Math::ceil((burn_dirty.get_end().y - su.burn_rect.position.y) / cz)) + 1, 0, su.burn_ny - 1);
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					const Vector2 xz = su.burn_rect.position + Vector2(x * cx, z * cz);
					su.burn[z * su.burn_nx + x] = fire ? fire->burn_age_at(Vector3(xz.x, 0.0f, xz.y)) : -1.0f;
				}
			}
		}
		const float cell = su.burn.is_empty() ? 2.0f : su.burn_rect.size.x / (su.burn_nx - 1);
		const Rect2 near = burn_dirty.grow(cell + su.max_footprint);
		for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
			if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
		}
		burn_dirty = Rect2();
		_stream_ground_reset();
		variants_waiting = true; // A new burn may need deferred fire variants.
		_copy_context(su);
	}
	// The stand changed: only where a species crossed its stand range are the tiles placed again.
	if (stand_dirty.has_area() && stream_jobs.is_empty()) {
		PlaceSetup &su = stream_setup;
		Rect2 changed = _update_stand(su, stand_dirty);
		variants_waiting = true; // A new strike or browse disc may need deferred variants (checked in process).
		if (changed.has_area() && !su.edge.is_empty()) {
			// The canopy's stages moved: the forest edge moves with them (a windthrow opens a new edge).
			LocalVector<float> old_edge;
			old_edge.resize(su.edge.size());
			for (uint32_t i = 0; i < su.edge.size(); i++) {
				old_edge[i] = su.edge[i];
			}
			_read_forest_edge(su);
			if (su.edge.size() != old_edge.size()) {
				changed = su.rect;
			} else {
				const float cx = su.edge_rect.size.x / (su.edge_nx - 1);
				const float cz = su.edge_rect.size.y / (su.edge_ny - 1);
				for (int i = 0; i < int(old_edge.size()); i++) {
					if (Math::abs(old_edge[i] - su.edge[i]) > 0.25f) {
						const Vector2 xz = su.edge_rect.position + Vector2((i % su.edge_nx) * cx, (i / su.edge_nx) * cz);
						changed = changed.merge(Rect2(xz - Vector2(cx, cz) * 0.5f, Vector2(cx, cz)));
					}
				}
			}
		}
		if (changed.has_area()) {
			const Rect2 near = changed.grow(su.max_footprint);
			for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
				if (Rect2(Vector2(kv.key) * ts, Vector2(ts, ts)).intersects(near)) {
					kv.value->stale = true;
				}
			}
		}
		stand_dirty = Rect2();
		_stream_ground_reset();
		_copy_context(su);
	}
	struct Pending {
		float d; // to the nearest view
		Vector2i tile;
		real_t order = 0.0; // _stream_order
		bool operator<(const Pending &p_o) const { return order < p_o.order; }
	};
	LocalVector<Pending> pending;
	uint32_t looked = 0;
	uint32_t built = 0;
	for (KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		const Rect2 tr = tile_rect(kv.key);
		// distance_xz(), margin_xz() and _stream_nearest_eye() from one reading of each view's distance.
		real_t nearest = Math::INF;
		real_t margin = Math::INF;
		Vector3 eye = c3;
		for (const StreamingView &v : stream_views.views) {
			const real_t dv = v.distance_xz(tr);
			margin = MIN(margin, dv - v.reach);
			if (dv < nearest) {
				nearest = dv;
				eye = v.from;
			}
		}
		const float d = nearest;
		if (margin > ts * 1.5f) {
			if (!gone.has(kv.key)) {
				gone.push_back(kv.key);
			}
			continue;
		}
		bool waits = false;
		looked += kv.value->held.size();
		for (TileSpecies &held : kv.value->held) {
			const PlaceSpecies &ps = stream_setup.species[held.species];
			if (ps.sp.is_null()) {
				continue;
			}
			const float range = ps.range;
			const float reach = MAX(ps.reach, range);
			if (!held.committed) {
				waits = waits || range <= 0.0f || d <= reach * 1.05f + ts * 0.5f;
			} else if (range > 0.0f && d > reach * 1.05f + ts * 1.5f) {
				take_out(held);
			} else if (ps.density_scaled && held.density != quality_density && (range <= 0.0f || d <= reach * 1.05f + ts * 0.5f)) {
				waits = true; // The quality level's share of the undergrowth changed.
			} else if (reach > range && held.keep < 1.0f && _stream_rank(range, reach, d, ts) > held.keep * 1.3f) {
				waits = true; // Closer: its cells need more of the tail's plants.
			} else if (ps.far_top > 0.0f && held.keep < 1.0f && eye.distance_to(held.eye) > 0.1f * d) {
				waits = true; // The eye moved a tenth of the way: the skyline from it is another.
			} else if (held.cell > 0.0f && _heavy_cell(ps, kv.key, ts) != held.cell) {
				waits = true; // A heavy species' tile changed distance band: cut finer or coarser.
			}
		}
		if (waits) {
			pending.push_back({ d, kv.key, _stream_order(tr) }); // Once, however many of its species wait.
		}
	}
	for (const Vector2i &key : gone) {
		StreamTile *t = stream_tiles[key];
		bool empty = true;
		for (TileSpecies &held : t->held) {
			empty = take_out(held) && empty;
		}
		if (!empty) {
			break;
		}
		plant_count -= t->out.count;
		if (stream_maps_job) {
			stream_graveyard.push_back(t);
		} else {
			memdelete(t);
		}
		stream_tiles.erase(key);
		stream_maps_dirty = true;
		shelter_dirty = true;
	}
	slow_step.part("changes");
	pending.sort();
	for (const Pending &p : pending) {
		StreamTile *t = stream_tiles[p.tile];
		const Vector3 eye = _stream_nearest_eye(tile_rect(p.tile));
		for (TileSpecies &held : t->held) {
			const int s = held.species;
			const float range = stream_setup.species[s].range;
			const float reach = MAX(stream_setup.species[s].reach, range);
			if (stream_setup.species[s].sp.is_null() || (range > 0.0f && p.d > reach * 1.05f + ts * 0.5f)) {
				continue;
			}
			float rank = reach > range ? _stream_rank(range, reach, p.d, ts) : 1.0f;
			if (held.committed) {
				const bool skyline_moved = stream_setup.species[s].far_top > 0.0f && held.keep < 1.0f && eye.distance_to(held.eye) > 0.1f * p.d;
				const bool cell_changed = held.cell > 0.0f && _heavy_cell(stream_setup.species[s], p.tile, ts) != held.cell;
				const bool share_changed = stream_setup.species[s].density_scaled && held.density != quality_density;
				if (!skyline_moved && !cell_changed && !share_changed && (rank <= held.keep * 1.3f || held.keep >= 1.0f)) {
					continue;
				}
				if (cell_changed && rank < held.keep) {
					rank = held.keep; // Recut for the cells alone: keep the plants it holds.
				}
				// The tail's plants for the nearer distance: the new cells first, then the old go, in one frame.
				LocalVector<MultiMeshInstance3D *> fresh;
				LocalVector<BlockRef> fresh_blocks;
				_commit_species(stream_setup, t->out, s, fresh, rank, &fresh_blocks);
				_stream_free_species(held);
				held.nodes = std::move(fresh);
				held.blocks = std::move(fresh_blocks);
			} else {
				_commit_species(stream_setup, t->out, s, held.nodes, rank, &held.blocks);
			}
			built++;
			held.committed = true;
			held.keep = rank;
			held.density = quality_density;
			held.eye = eye;
			held.cell = held.nodes.is_empty() && !held.blocks.is_empty() ? 0.0f : _heavy_cell(stream_setup.species[s], p.tile, ts);
		}
		if (OS::get_singleton()->get_ticks_usec() - t0 > budget) {
			busy = true;
			why |= 1;
			break;
		}
	}
	perf_feature_add(PERF_PLANT_KINDS_LOOKED, looked);
	perf_feature_add(PERF_PLANT_KINDS_BUILT, built);

	slow_step.part("commit");

	// Missing tiles within the radius, nearest first, as many at once as there are workers.
	const int max_jobs = MAX(1, WorkerThreadPool::get_singleton()->get_thread_count());
	if (int(stream_jobs.size()) < max_jobs && !holes_dirty.has_area() && !burn_dirty.has_area() && !stand_dirty.has_area() && !removal_dirty.has_area()) {
		const Rect2i map_tiles(Vector2i(int(Math::floor(rect.position.x / ts)), int(Math::floor(rect.position.y / ts))),
				Vector2i(int(Math::ceil((rect.position.x + rect.size.x) / ts)) - int(Math::floor(rect.position.x / ts)),
						int(Math::ceil((rect.position.y + rect.size.y) / ts)) - int(Math::floor(rect.position.y / ts))));
		LocalVector<Pending> missing;
		HashSet<Vector2i> seen;
		for (const StreamingView &v : stream_views.views) {
			// The tiles round each view's reach (a capsule from its position to where it leads).
			const Vector2 lo(MIN(v.from.x, v.to.x) - v.reach, MIN(v.from.z, v.to.z) - v.reach);
			const Vector2 hi(MAX(v.from.x, v.to.x) + v.reach, MAX(v.from.z, v.to.z) + v.reach);
			const Vector2i first_tile(int(Math::floor(lo.x / ts)) - 1, int(Math::floor(lo.y / ts)) - 1);
			const Vector2i end_tile(int(Math::ceil(hi.x / ts)) + 1, int(Math::ceil(hi.y / ts)) + 1);
			const Rect2i span = Rect2i(first_tile, end_tile - first_tile).intersection(map_tiles);
			for (int tz = span.position.y; tz < span.get_end().y; tz++) {
				for (int tx = span.position.x; tx < span.get_end().x; tx++) {
					const Vector2i tile(tx, tz);
					if (seen.has(tile)) {
						continue;
					}
					seen.insert(tile);
					const StreamTile *const *have = stream_tiles.getptr(tile);
					if (have && !(*have)->stale) {
						continue;
					}
					const Rect2 tr = tile_rect(tile);
					if (stream_views.margin_xz(tr) > (have ? ts * 1.5f : 0.0f)) {
						continue; // A stale tile is replaced as far out as tiles are kept.
					}
					bool queued = false;
					for (const StreamJob *job : stream_jobs) {
						queued = queued || job->tiles.has_point(tile);
					}
					if (!queued) {
						missing.push_back({ float(stream_views.distance_xz(tr)), tile, _stream_order(tr) });
					}
				}
			}
		}
		missing.sort();
		busy = busy || !missing.is_empty();
		why |= missing.is_empty() ? 0 : 2;
		// Each job places its tiles over their halo, where the neighbours' plants are worked out again. With more tiles
		// missing than workers (a camera that jumped), a job takes a block of them, up to 4 x 4: the halo is shared, and
		// every tile comes out the same. The nearest first, and no block wider than it is far away: what the camera stands on
		// comes a tile at a time, as a block shows nothing until its last tile is done.
		int widest = 1;
		while (widest < STREAM_BLOCK_MAX && int(missing.size()) > max_jobs * widest * widest) {
			widest *= 2;
		}
		HashSet<Vector2i> open;
		if (widest > 1) {
			for (const Pending &p : missing) {
				open.insert(p.tile);
			}
		}
		int rocks_waiting = 0;
		for (uint32_t i = 0; i < missing.size() && int(stream_jobs.size()) < max_jobs; i++) {
			Rect2i tiles(missing[i].tile, Vector2i(1, 1));
			if (widest > 1) {
				if (!open.has(missing[i].tile)) {
					continue; // In a block queued just now.
				}
				int block = widest;
				while (block > 1 && missing[i].d < block * ts) {
					block /= 2;
				}
				const Vector2i corner(int(Math::floor(double(tiles.position.x) / block)) * block, int(Math::floor(double(tiles.position.y) / block)) * block);
				for (int pass = 0; pass < 2; pass++) { // The missing tiles' bounds in the block, then all of them taken.
					for (int k = 0; k < block * block; k++) {
						const Vector2i tile = corner + Vector2i(k % block, k / block);
						if (!open.has(tile)) {
							continue;
						}
						if (pass == 0) {
							tiles = tiles.merge(Rect2i(tile, Vector2i(1, 1)));
						} else {
							open.erase(tile);
						}
					}
				}
			}
			const Rect2 job_rect(Vector2(tiles.position) * ts, Vector2(tiles.size) * ts);
			if (!_rocks_ready(stream_setup, job_rect)) {
				// Its stones are being placed on workers: the tile waits, not the frame.
				if (++rocks_waiting + int(stream_jobs.size()) >= max_jobs) {
					break;
				}
				continue;
			}
			StreamJob *job = memnew(StreamJob);
			job->field = this;
			job->tiles = tiles;
			job->density = stream_setup.preview_density;
			// A rock_field's stones round the tiles, fetched here on the main thread (RockField3D places its cells here).
			slow_step.part("missing");
			job->own_rocks = _rocks_for(stream_setup, Rect2(Vector2(tiles.position) * ts, Vector2(tiles.size) * ts), false, job->rocks);
			slow_step.part("rocks");
			job->order = _stream_order(Rect2(Vector2(tiles.position) * ts, Vector2(tiles.size) * ts));
			job->ground = stream_ground;
			stream_jobs.push_back(job);
			MutexLock lock(stream_queue_mutex);
			stream_queue.push_back(job);
		}
		_stream_runners_start();
	}
	_stream_ground_trim(centre);
	busy = busy || !stream_jobs.is_empty();
	why |= stream_jobs.is_empty() ? 0 : 4;
	slow_step.part("missing");
	if (_update_far_shell(centre, t0, budget)) {
		busy = true;
		why |= 8;
	}
	slow_step.part("far_shell");
	if (_update_far_trees(centre, t0, budget)) {
		busy = true;
		why |= 8;
	}
	slow_step.part("far_trees");
	if (_stream_change_waiting()) {
		// A burn, the holes or the stand changed and the tiles under it are not yet placed again (or the change is
		// not yet looked at): not settled, so a still taken now would miss it (a pasture disc's dung and roughs).
		busy = true;
		why |= 64;
	}

	// The maps (canopy, stand, floor, far colour), a couple of times a second at most.
	stream_maps_wait -= p_delta;
	if (centre.distance_to(stream_maps_centre) > stream_maps_radius * 0.25f) {
		stream_maps_dirty = true;
	}
	if (stream_maps_dirty && stream_maps_wait <= 0.0 && !stream_maps_job) {
		_stream_publish(centre);
		stream_maps_dirty = false;
		stream_maps_wait = 0.5;
	}
	slow_step.part("maps_publish");
	stream_frame_max_msec = MAX(stream_frame_max_msec, (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
	const bool was_idle = stream_idle;
	stream_idle = !busy && !stream_maps_dirty && !stream_maps_job && draw_blocks_rebuild.is_empty(); // Blocks waiting in cells: not settled yet.
	stream_busy_why = why | (stream_maps_dirty ? 16 : 0) | (stream_maps_job ? 32 : 0);
	if (stream_idle && !was_idle) {
		emit_signal(SNAME("populated"));
	}
}

// The maps over the tiles placed so far, computed on a worker (about 20 ms for a 200 m radius of
// oak wood); the tiles it reads stay alive until it is done.
void VegetationField3D::_stream_publish(const Vector2 &p_centre) {
	stream_maps_centre = p_centre;
	const Rect2 &rect = stream_setup.rect;
	StreamMapsJob *job = memnew(StreamMapsJob);
	job->field = this;
	LocalVector<const LocalVector<Deadwood> *> deadwood_lists;
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		job->crowns.push_back(&kv.value->out.crowns);
		job->far.push_back(&kv.value->out.far);
		deadwood_lists.push_back(&kv.value->out.deadwood);
	}
	_publish_deadwood(deadwood_lists);
	// Shade maps near the centre on fine cells; far colour out to the radius.
	const float mr = MIN(stream_maps_radius, stream_radius);
	job->maps.maps_rect = Rect2(p_centre - Vector2(mr, mr), Vector2(mr, mr) * 2.0f).intersection(rect);
	job->maps.far_rect = Rect2(p_centre - Vector2(stream_radius, stream_radius), Vector2(stream_radius, stream_radius) * 2.0f).intersection(rect);
	_maps_wants(job->maps);
	job->task = WorkerThreadPool::get_singleton()->add_native_task(&VegetationField3D::_stream_maps_job, job, false, "VegetationField3D maps");
	stream_maps_job = job;
}

void VegetationField3D::_stream_maps_job(void *p_job) {
	StreamMapsJob *job = static_cast<StreamMapsJob *>(p_job);
	_compute_maps(job->maps, job->crowns, job->far);
	job->done.set();
}

// Waits for the maps job, applies its maps (unless only clearing) and frees the tiles it held.
void VegetationField3D::_stream_maps_finish() {
	if (!stream_maps_job) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_task_completion(stream_maps_job->task);
	if (stream_setup_valid) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		_apply_maps(stream_maps_job->maps);
		_publish_near_radius(stream_radius);
		stream_publish_msec = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	}
	memdelete(stream_maps_job);
	stream_maps_job = nullptr;
	for (StreamTile *t : stream_graveyard) {
		memdelete(t);
	}
	stream_graveyard.clear();
}

// Main-thread cost of streaming: the slowest frame since the last call (reset here) and the last
// map publish, both in milliseconds.
Dictionary VegetationField3D::get_stream_stats() {
	Dictionary d;
	d["tiles"] = stream_tiles.size();
	d["jobs"] = stream_jobs.size();
	d["frame_max_msec"] = stream_frame_max_msec;
	d["publish_msec"] = stream_publish_msec;
	d["busy"] = stream_busy_why;
	stream_frame_max_msec = 0.0;
	return d;
}

void VegetationField3D::set_streaming(bool p_enable) {
	if (streaming == p_enable) {
		return;
	}
	streaming = p_enable;
	if (!is_inside_tree() || (Engine::get_singleton()->is_editor_hint() && !editor_preview)) {
		return;
	}
	_clear_generated();
	if (streaming) {
		set_process_internal(true);
	} else if (populate_on_ready) {
		queue_populate();
	}
}

// The editor's READY: follow the data map and place, as the game does, without the game-time systems.
void VegetationField3D::_editor_ready() {
	if (!editor_preview || !is_inside_tree()) {
		return;
	}
	TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	if (map) {
		const Callable cb = callable_mp(this, &VegetationField3D::_on_map_baked);
		if (!map->is_connected(SNAME("baked"), cb)) {
			map->connect(SNAME("baked"), cb);
			map->connect(SNAME("bake_applying"), callable_mp(this, &VegetationField3D::_on_map_bake_applying));
			map->connect(SNAME("climate_applying"), callable_mp(this, &VegetationField3D::_on_map_bake_applying));
			map->connect(SNAME("climate_baked"), callable_mp(this, &VegetationField3D::_on_map_climate_baked));
		}
		if (map->is_baked() && populate_on_ready && !streaming) {
			queue_populate();
		}
	}
	set_process_internal(streaming);
}

void VegetationField3D::set_editor_preview(bool p_enable) {
	if (editor_preview == p_enable) {
		return;
	}
	editor_preview = p_enable;
	if (!is_inside_tree() || !Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (editor_preview) {
		_editor_ready();
		TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
		if (map && map->is_baked() && !streaming && !populate_on_ready) {
			queue_populate();
		}
	} else {
		set_process_internal(false);
		_clear_generated();
	}
}

Callable VegetationField3D::get_populate_button() {
	return callable_mp(this, &VegetationField3D::queue_populate);
}

Callable VegetationField3D::get_clear_button() {
	return callable_mp(this, &VegetationField3D::clear);
}

// The density mask changed over p_area (world x, z; empty: anywhere): a streaming field places those tiles again, any
// other field is populated again.
void VegetationField3D::_on_exclusions_changed(const Rect2 &p_area) {
	if (!is_inside_tree() || (Engine::get_singleton()->is_editor_hint() && !editor_preview)) {
		return;
	}
	const bool burst = _edit_note();
	if (streaming) {
		exclusion_dirty = exclusion_dirty.has_area() ? exclusion_dirty.merge(p_area) : p_area;
	} else if (populate_on_ready) {
		if (burst) {
			_edit_quiet_check(); // populated once the drag stops
		} else {
			queue_populate();
		}
	}
}

// An edit came in (a mask stroke, a keep-out moved): true when it follows another within EDIT_QUIET_USEC, a burst
// (editor-tools.md H). Only in the editor; a game's edits are placed in full.
bool VegetationField3D::_edit_note() {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return false;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (edit_last_usec != 0 && now - edit_last_usec < EDIT_QUIET_USEC) {
		edit_burst = true;
	}
	edit_last_usec = now;
	return edit_burst;
}

// A field that does not stream is populated whole, too slow to follow a drag: it waits until the burst has been quiet.
void VegetationField3D::_edit_quiet_check() {
	if (edit_populate_waiting || !is_inside_tree()) {
		return; // already looking each frame
	}
	if (OS::get_singleton()->get_ticks_usec() - edit_last_usec >= EDIT_QUIET_USEC) {
		edit_burst = false;
		queue_populate();
		return;
	}
	// Looked at again next frame (a frame signal, as the editor runs no node processing for a field that does not stream).
	edit_populate_waiting = true;
	get_tree()->connect(SNAME("process_frame"), callable_mp(this, &VegetationField3D::_edit_quiet_fired), CONNECT_ONE_SHOT);
}

void VegetationField3D::_edit_quiet_fired() {
	edit_populate_waiting = false;
	_edit_quiet_check();
}

void VegetationField3D::_read_biome(PlaceSetup &r_setup) const {
	r_setup.biome_img.unref();
	r_setup.biome_rect = Rect2();
	r_setup.biome_channel = -1;
	if (biome_channel < 0 || biome_map.is_null() || !biome_map_rect.has_area()) {
		return;
	}
	r_setup.biome_img = biome_map->get_image();
	if (r_setup.biome_img.is_valid() && r_setup.biome_img->is_compressed()) {
		r_setup.biome_img = r_setup.biome_img->duplicate();
		r_setup.biome_img->decompress();
	}
	r_setup.biome_rect = biome_map_rect;
	r_setup.biome_channel = biome_channel;
}

float VegetationField3D::get_biome_share_at(const Vector3 &p_position) const {
	PlaceSetup s;
	_read_biome(s);
	return biome_share_at(s.biome_img.ptr(), s.biome_rect, Vector2(p_position.x, p_position.z), s.biome_channel);
}

void VegetationField3D::notify_density_mask_changed(const Rect2 &p_area) {
	if (!is_inside_tree()) {
		return;
	}
	const bool burst = _edit_note();
	if (streaming) {
		const Rect2 area = p_area.has_area() ? p_area : Rect2(Vector2(-1e7, -1e7), Vector2(2e7, 2e7));
		mask_dirty = mask_dirty.has_area() ? mask_dirty.merge(area) : area;
	} else if (burst) {
		_edit_quiet_check(); // populated once the stroke stops
	} else {
		queue_populate();
	}
}

void VegetationField3D::queue_populate() {
	if (populate_queued) {
		return;
	}
	populate_queued = true;
	// Next frame rather than deferred: in a deferred-call flush the editor's progress dialog cannot open, and a world's
	// populate there froze the editor silently (found by the freeze watch, editor-tools.md "Finding silent freezes").
	WorldProgress::call_soon(callable_mp(this, &VegetationField3D::_queued_populate));
}

void VegetationField3D::_queued_populate() {
	populate_queued = false;
	if (is_inside_tree()) {
		populate();
	}
}

bool VegetationField3D::_path_traced() const {
	Viewport *vp = get_viewport();
	if (!vp || !vp->is_using_pathtracing()) {
		return false;
	}
	const Ref<Environment> env = WeatherSkyMaterial::find_environment(const_cast<VegetationField3D *>(this));
	return env.is_valid() && env->is_pathtracing_enabled();
}

// Whether this field's plants are in a ray tracing scene: the path tracer's, or the one ray traced GI gathers from while
// the picture stays raster (RenderForwardClusteredPT::raytraced_gi_is_used() and raytraced_gi_fits()).
bool VegetationField3D::_rays_traced() const {
	if (!is_inside_tree()) {
		return false;
	}
	if (_path_traced()) {
		return true;
	}
	if (!GLOBAL_GET_CACHED(bool, "rendering/raytraced_gi/enabled") || OS::get_singleton()->get_current_rendering_method() != "forward_plus") {
		return false;
	}
	const Viewport *vp = get_viewport();
	const RenderingDevice *rd = RenderingDevice::get_singleton();
	return vp && vp->is_using_pathtracing() && vp->get_msaa_3d() == Viewport::MSAA_DISABLED && rd && rd->has_feature(RenderingDevice::SUPPORTS_RAYTRACING_PIPELINE);
}

// The near swap's crossfade margins: both cells draw inside them, dithered in and out, which the
// path tracer does not do; it would trace the plants there twice. Margins off while traced.
void VegetationField3D::_set_swap_margins(bool p_traced) {
	for (int i = 0; i < get_child_count(true); i++) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(get_child(i, true));
		if (!gi || gi->get_visibility_range_fade_mode() != GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF) {
			continue;
		}
		const float begin = gi->get_visibility_range_begin();
		if (begin > 0.0f) {
			gi->set_visibility_range_begin_margin(p_traced ? 0.0f : MAX(begin * 0.1f, 1.0f));
		}
		if (String(gi->get_name()).contains("Near")) {
			const float end = gi->get_visibility_range_end();
			gi->set_visibility_range_end_margin(p_traced ? 0.0f : MAX(end * 0.1f, 1.0f));
		}
	}
}

void VegetationField3D::_update_impostors(bool p_traced) {
	impostors_traced = p_traced;
	motion_bound_all = true; // Other meshes in the same cells.
	_draw_blocks_recommit();
	if (has_near_swap) {
		_set_swap_margins(p_traced);
	}
	for (uint32_t i = 0; i < impostor_cells.size(); i++) {
		Ref<MultiMesh> mm = impostor_cells[i]->get_multimesh();
		if (mm.is_valid()) {
			mm->set_mesh(p_traced ? Ref<Mesh>(impostor_meshes[i]->get_meta(SNAME("impostor_of"))) : impostor_meshes[i]);
		}
	}
}

// The map's data is about to be replaced: nothing of ours may still be reading it. The streamed plants go now, in place
// of a moment later in _on_map_baked().
void VegetationField3D::_on_map_bake_applying() {
	_canopy_wait();
	_drop_far_shell_jobs();
	if (streaming) {
		_stream_clear();
	}
}

// Another climate in play: the streamed plants grow where it lets them. Placed ones wait for populate(), as before.
void VegetationField3D::_on_map_climate_baked() {
	if (streaming) {
		_on_map_baked();
	}
}

void VegetationField3D::_on_map_baked() {
	if (streaming) {
		_clear_generated(); // Placed again from the new map, around the centre.
		// Out to the same radius again in a moment: keep it published meanwhile, so the terrain's
		// far blend does not jump back to its own far_start for the frames the tiles take.
		_publish_near_radius(stream_radius);
		set_process_internal(true);
	} else if (populate_on_ready) {
		queue_populate();
	}
}

// The generator's holes (TerrainGenerator3D.add_hole()), followed once found through the data map.
void VegetationField3D::_follow_holes(TerrainDataMap3D *p_map) {
	TerrainGenerator3D *gen = VegetationHoles::source_of(p_map);
	if (!gen || gen->get_instance_id() == hole_source) {
		return;
	}
	const Callable on_holes = callable_mp(this, &VegetationField3D::_on_holes_changed);
	if (Object *old = ObjectDB::get_instance(hole_source)) {
		if (old->is_connected(SNAME("holes_changed"), on_holes)) {
			old->disconnect(SNAME("holes_changed"), on_holes);
		}
	}
	hole_source = gen->get_instance_id();
	gen->connect(SNAME("holes_changed"), on_holes);
}

// Streamed tiles still to be placed or swapped in (a burn, the holes, the stand or a flood changed under them, or the
// camera moved on), plus one for each change waiting to mark its tiles; 0 once the field shows its current state.
// A change waiting to mark its tiles: a burn, the holes or the stand changed over the streamed area, or the stand moved
// on and _follow_stand has not yet looked (it looks twice a second).
bool VegetationField3D::_stream_change_waiting() const {
	if (burn_dirty.has_area() || holes_dirty.has_area() || stand_dirty.has_area()) {
		return true;
	}
	const WorldStand *stand = stand_follow ? WorldContracts::stand() : nullptr;
	return stand && stream_setup_valid && stand->get_stand_generation() != stand_seen;
}

TypedArray<Vector2i> VegetationField3D::get_stream_tiles() const {
	TypedArray<Vector2i> r;
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		r.push_back(kv.key);
	}
	return r;
}

int VegetationField3D::get_stream_pending() const {
	if (!streaming) {
		return 0;
	}
	int n = int(stream_jobs.size());
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		n += kv.value->stale ? 1 : 0;
	}
	n += burn_dirty.has_area() ? 1 : 0;
	n += holes_dirty.has_area() ? 1 : 0;
	n += stand_dirty.has_area() ? 1 : 0;
	n += (!stand_dirty.has_area() && _stream_change_waiting() && !burn_dirty.has_area() && !holes_dirty.has_area()) ? 1 : 0; // the stand moved on, not yet looked at
	n += removal_dirty.has_area() ? 1 : 0;
	const WorldFire *fire = WorldContracts::fire();
	n += (burn_follow && fire && fire->get_burn_generation() != burn_seen) ? 1 : 0;
	return n;
}

// Burn ages changed (WorldFire.burn_changed, a live fire or a scar placed, moved or aged): the streamed tiles over
// the area are placed again (_stream_update, once no tile is being placed); a populated field populates again.
void VegetationField3D::_follow_burns(double p_delta) {
	// Every frame: the generation is one integer to compare, and a scar placed just before a shot (or a fire's front)
	// must not wait on a timer that counts game time, which a slow or fixed-step frame barely advances.
	if (!burn_follow) {
		return;
	}
	const WorldFire *fire = WorldContracts::fire();
	if (!fire || fire->get_burn_generation() == burn_seen) {
		return;
	}
	Rect2 area;
	if (!fire->burn_changes_since(burn_seen, area)) {
		area = Rect2(-1e6f, -1e6f, 2e6f, 2e6f);
	}
	burn_seen = fire->get_burn_generation();
	if (!area.has_area()) {
		return;
	}
	if (streaming) {
		if (stream_setup_valid && area.intersects(stream_setup.rect)) {
			burn_dirty = burn_dirty.has_area() ? burn_dirty.merge(area) : area;
		}
	} else if (plant_count > 0) {
		queue_populate();
	}
}

// The flood marks over a tile: high_water_at on a 3 x 3 lattice (corners, edge middles, centre), each peak to 5 cm
// and age to 30 days (RULE_FLOOD_AGE fades over months), hashed; no mark hashes apart from any mark.
uint64_t VegetationField3D::_flood_key(const Vector2i &p_tile, float p_ts) const {
	const WorldWater *water = WorldContracts::water();
	uint64_t h = 0x9E3779B97F4A7C15ull;
	for (int j = 0; j < 3; j++) {
		for (int i = 0; i < 3; i++) {
			const Vector3 at((p_tile.x + 0.5f * i) * p_ts, 0.0f, (p_tile.y + 0.5f * j) * p_ts);
			const Vector4 hw = water ? water->high_water_at(at) : Vector4(-Math::INF, -1.0f, 0.0f, 0.0f);
			const bool known = hw.x > -1e20f && hw.y >= 0.0f;
			const int64_t peak = known ? int64_t(Math::floor(hw.x * 20.0f)) : INT64_MIN;
			const int64_t age = known ? int64_t(Math::floor(hw.y / 30.0f)) : -1;
			h = hash_murmur3_one_64(uint64_t(peak), hash_murmur3_one_64(uint64_t(age), h));
		}
	}
	return h == 0 ? 1 : h;
}

// A flood peaked, fell or aged (WorldWater.high_water_at: a river's storm, a lake's flood, the sea's storm run-up):
// streamed tiles whose marks changed are placed again, each swapped in when its replacement is ready (the wrack moves
// to the new line; the old one goes). Twice the burn check's interval: marks move over hours, not seconds.
void VegetationField3D::_follow_floods(double p_delta) {
	flood_check -= p_delta;
	if (flood_check > 0.0 || !streaming || !stream_setup_valid) {
		return;
	}
	flood_check = 2.0;
	bool wanted = false;
	for (const PlaceSpecies &ps : stream_setup.species) {
		wanted = wanted || (ps.sp.is_valid() && ps.sp->uses_high_water()) || !ps.flood_marks.is_empty();
	}
	if (!wanted) {
		flood_follow = false;
		return;
	}
	const float ts = stream_setup.tile_size;
	bool moved = false;
	for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
		StreamTile *t = kv.value;
		const uint64_t key = _flood_key(kv.key, ts);
		if (!flood_follow || t->flood_key == 0) {
			t->flood_key = key; // First look (or the species came in): the tile was placed with these marks.
			continue;
		}
		if (key != t->flood_key && !t->stale) {
			t->stale = true; // Placed again; the old one shows until the new one is in.
			t->flood_key = key;
			flood_tiles++;
			moved = true;
		}
	}
	if (moved) {
		_stream_ground_reset();
	}
	flood_follow = true;
}

// A hay meadow mown, or its days moved on (GrassField3D.get_hay_generation): streamed tiles with a herb that is cut
// are placed again; a populated field populates again.
void VegetationField3D::_follow_hay(double p_delta) {
	hay_check -= p_delta;
	if (hay_check > 0.0) {
		return;
	}
	hay_check = 1.0;
	const uint64_t g = GrassField3D::get_hay_generation();
	if (g == hay_seen) {
		return;
	}
	if (hay_seen == 0) {
		hay_seen = g; // Nothing placed yet.
		return;
	}
	hay_seen = g;
	if (streaming && stream_setup_valid) {
		bool wanted = false;
		for (const PlaceSpecies &ps : stream_setup.species) {
			wanted = wanted || ps.hay_cut;
		}
		if (wanted) {
			for (const KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
				kv.value->stale = true; // Placed again; the old one shows until the new one is in.
			}
			_stream_ground_reset();
		}
	} else if (!streaming && plant_count > 0) {
		queue_populate();
	}
}

// Stand ages or disturbances changed (WorldStand.stand_changed: a disturbance added, aged or removed, years passing,
// fire's burns): streamed tiles are placed again where a species crossed its stand range (_stream_update); a
// populated field populates again.
void VegetationField3D::_follow_stand(double p_delta) {
	stand_check -= p_delta;
	if (!stand_follow || stand_check > 0.0) {
		return;
	}
	stand_check = 0.5;
	const WorldStand *stand = WorldContracts::stand();
	if (!stand || stand->get_stand_generation() == stand_seen) {
		return;
	}
	Rect2 area;
	if (!stand->stand_changes_since(stand_seen, area)) {
		area = Rect2(-1e6f, -1e6f, 2e6f, 2e6f);
	}
	stand_seen = stand->get_stand_generation();
	if (!area.has_area()) {
		return;
	}
	if (streaming) {
		if (stream_setup_valid && area.intersects(stream_setup.rect)) {
			stand_dirty = stand_dirty.has_area() ? stand_dirty.merge(area) : area;
		}
	} else if (plant_count > 0) {
		queue_populate();
	}
}

// Crop fields came, went or moved (GrassField3D.fields): rebuild clear of them.
void VegetationField3D::_on_crop_fields_changed() {
	_on_holes_changed(Rect2(-1e6f, -1e6f, 2e6f, 2e6f));
}

void VegetationField3D::_on_holes_changed(const Rect2 &p_rect) {
	if (streaming) {
		if (stream_setup_valid) {
			holes_dirty = holes_dirty.has_area() ? holes_dirty.merge(p_rect) : p_rect;
		}
	} else if (plant_count > 0 || populate_on_ready) {
		queue_populate();
	}
}

void VegetationField3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_to_group(SNAME("_vegetation_fields")); // for the nodes that look the fields up while the game runs
			if (WorldContracts *wc = WorldContracts::get_singleton()) {
				const Callable cb = callable_mp(this, &VegetationField3D::_on_exclusions_changed);
				if (!wc->is_connected(SNAME("exclusions_changed"), cb)) {
					wc->connect(SNAME("exclusions_changed"), cb);
				}
			}
		} break;
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				_editor_ready();
				break;
			}
			add_to_group(SNAME("vegetation_crop_aware"));
			_update_bark_detail();
			_read_world_trails();
			TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
			if (map) {
				// Repopulate whenever the map is baked again (terrain edits).
				map->connect(SNAME("baked"), callable_mp(this, &VegetationField3D::_on_map_baked));
				map->connect(SNAME("bake_applying"), callable_mp(this, &VegetationField3D::_on_map_bake_applying));
				map->connect(SNAME("climate_applying"), callable_mp(this, &VegetationField3D::_on_map_bake_applying));
				map->connect(SNAME("climate_baked"), callable_mp(this, &VegetationField3D::_on_map_climate_baked));
				_follow_holes(map);
				if (map->is_baked() && populate_on_ready && !streaming) {
					queue_populate();
				}
			}
			// Always: the contact trample field steps here (and streaming, when on).
			set_process_internal(true);
		} break;
		case NOTIFICATION_DISABLED: {
			if (contact_trample_owner == this) { // Another field may step it.
				contact_trample.release();
				contact_trample_owner = nullptr;
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_canopy_wait(); // it reads the data map, which may leave with us
			_drop_far_shell_jobs(); // so do these
			if (WorldContracts *wc = WorldContracts::get_singleton()) {
				const Callable cb = callable_mp(this, &VegetationField3D::_on_exclusions_changed);
				if (wc->is_connected(SNAME("exclusions_changed"), cb)) {
					wc->disconnect(SNAME("exclusions_changed"), cb);
				}
			}
			if (plant_color_registered) {
				WorldContracts::unregister_plant_color(this);
				plant_color_registered = false;
			}
			if (contact_trample_owner == this) {
				contact_trample.release();
				contact_trample_owner = nullptr;
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			if (canopy_job) {
				WorkerThreadPool::get_singleton()->wait_for_group_task_completion(canopy_job->group);
				memdelete(canopy_job);
				canopy_job = nullptr;
			}
			_clear_generated();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			slow_step.begin();
			if (canopy_job && WorkerThreadPool::get_singleton()->is_group_task_completed(canopy_job->group)) {
				_canopy_wait(); // a canopy build on workers lands
			}
			if (Engine::get_singleton()->is_editor_hint()) {
				// Editor preview: streaming round the editor's view only; no trampling, fire, floods or far views.
				if (editor_preview && streaming) {
					_stream_update(get_process_delta_time());
					_draw_blocks_flush();
				}
				impostor_check -= get_process_delta_time();
				if (impostor_check <= 0.0) {
					impostor_check = 0.25;
					if ((streaming || placed_setup_valid) && _draw_blocks_wanted() != draw_blocks_active) {
						_draw_blocks_recommit(); // Ray traced GI was switched.
					}
				}
				break;
			}
			slow_step.part("canopy_lands");
			_contact_trample_step(get_process_delta_time());
			slow_step.part("trample");
			_motion_bound_step(get_process_delta_time());
			// A few times a second: has path tracing been switched on or off?
			impostor_check -= get_process_delta_time();
			if (impostor_check <= 0.0) {
				impostor_check = 0.25;
				const bool traced = _path_traced();
				if (traced != impostors_traced) {
					_update_impostors(traced);
				} else if ((streaming || placed_setup_valid) && _draw_blocks_wanted() != draw_blocks_active) {
					_draw_blocks_recommit(); // Ray traced GI was switched, or a gpu_driven setting changed.
				}
			}
			slow_step.part("bounds_impostors");
			_follow_burns(get_process_delta_time());
			_follow_floods(get_process_delta_time());
			_follow_hay(get_process_delta_time());
			_follow_stand(get_process_delta_time());
			slow_step.part("follow_burns_floods_hay_stand");
			_follow_canopy_season(get_process_delta_time());
			slow_step.part("canopy_season");
			_follow_trails(get_process_delta_time());
			if (variants_waiting && streaming && stream_setup_valid && stream_jobs.is_empty()) {
				// A new burn, strike or browse disc (trees.md 5bc): deferred variants it needs grow on a worker; once in,
				// the field streams again with them.
				variants_check -= get_process_delta_time();
				if (variants_check <= 0.0) {
					variants_check = 0.25;
					LocalVector<int> grown;
					const bool grew_now = _realize_variants(stream_setup, false, &grown);
					if (grew_now) {
						// Only the grown species are set up again (their meshes and variant tables; their place in
						// the order and their halos stay), and every tile is placed again, the old one showing until
						// its replacement is in, so nothing blinks out and the frame is not held for a whole setup.
						const real_t pixel = VegetationDetail::pixel_angle(this, detail_reference_height);
						for (int s : grown) {
							if (s >= int(stream_setup.species.size())) {
								continue;
							}
							PlaceSpecies &old = stream_setup.species[s];
							const int nebkha_slot = old.nebkha_slot;
							const bool desert_shrub = old.desert_shrub;
							const Vector2 colonnade = old.colonnade;
							const float halo = old.halo;
							const bool canopy_after = old.canopy_after;
							const Ref<PlantSpecies> sp = old.sp;
							stream_setup.species[s] = PlaceSpecies();
							_setup_species(stream_setup, s, sp, pixel);
							PlaceSpecies &ps = stream_setup.species[s];
							ps.nebkha_slot = nebkha_slot;
							ps.desert_shrub = desert_shrub;
							ps.colonnade = colonnade;
							ps.halo = halo;
							ps.canopy_after = canopy_after;
						}
						_copy_context(stream_setup);
						for (KeyValue<Vector2i, StreamTile *> &kv : stream_tiles) {
							kv.value->stale = true;
						}
						_stream_ground_reset();
					}
				}
			}
			slow_step.part("variants_trails");
			if (streaming) {
				if (still_shot && still_frozen && _stream_centre().distance_to(still_at) >= 0.5f) {
					still_frozen = false;
				}
				if (!(still_shot && still_frozen)) {
					const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
					_stream_update(get_process_delta_time());
					const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
					const uint32_t nodes_before = draw_block_nodes_built;
					block_frame_patches = 0;
					block_frame_overflow = 0;
					block_frame_rebuilds = 0;
					_draw_blocks_flush();
					slow_step.part("draw_blocks");
					stream_frame_usec = t1 - t0;
					block_frame_usec = OS::get_singleton()->get_ticks_usec() - t1;
					block_frame_nodes = draw_block_nodes_built - nodes_before;
					if (still_shot && stream_idle && stream_setup_valid && draw_blocks_rebuild.is_empty()) {
						// Settled: freeze, and drop the placement patterns (rebuilt if it moves on).
						still_frozen = true;
						still_at = _stream_centre();
						patterns.clear();
						_stream_ground_reset();
					}
				}
			}
			if (!lazy_near.is_empty()) {
				_lazy_near_update(_stream_centre());
			}
			slow_step.part("lazy_near");
			if (_far_view_active()) {
				_far_view_step();
				slow_step.part("far_view");
			}
			slow_step.end(get_name());
		} break;
	}
}

VegetationField3D *VegetationField3D::contact_trample_owner = nullptr;

// One VegetationField3D keeps the ground cover's trample field when no GrassField3D does (grass keeps its own, with
// its wear and recovery tuned to the sward): bodies then lay herbs, ferns and heath down on bare ground too.
// The plant cells' motion bounds (vegetation_motion_bound.h): the most the plant shader moves a vertex from rest
// at the strongest wind the weather blows (WeatherMap3D.get_wind_speed_bound(), stepped up to a power of 1.1 so the
// per-mesh bounds are reused), times the cell's largest record scale. Without a weather map or with a snowpack (it
// presses the plants without saying where), the hard caps. Cells join the pressable group, so trample maps that
// change under them redraw their shadows. A cell's bound is worked out once, when it is made or its mesh or scale
// changes, and all of them again only when the wind's bound does: going over every cell twice a second was a quarter of
// a walking field's step. Then MOTION_BOUND_SWEEP a step: at once, 6,000 cells took 10 to 25 ms of one frame, and their
// kept shadows all drew anew in it.
void VegetationField3D::_motion_bound_step(double p_delta) {
	motion_bound_clock -= p_delta;
	// Not while cells still wait for the last bound: wind that changes at every look would start over each time, and the
	// cells at the end never have their turn.
	if ((motion_bound_clock <= 0.0 && motion_bound_sweep.is_empty()) || motion_bound_speed < 0.0f) {
		motion_bound_clock = 0.5;
		const float speed = VegetationMotionBound::wind_speed_bound();
		if (speed != motion_bound_speed || VegetationMotionBound::wind_response() != motion_bound_response) {
			motion_bound_speed = speed;
			motion_bound_response = VegetationMotionBound::wind_response();
			motion_offsets.clear();
			motion_bound_sweep.clear();
			for (int i = 0; i < get_child_count(true); i++) {
				motion_bound_sweep.push_back(get_child(i, true)->get_instance_id());
			}
		}
	}
	if (motion_bound_all) {
		motion_bound_all = false;
		motion_bound_sweep.clear();
		for (int i = 0; i < get_child_count(true); i++) {
			_motion_bound_cell(Object::cast_to<MultiMeshInstance3D>(get_child(i, true)));
		}
	} else {
		for (const ObjectID &id : motion_bound_cells) {
			_motion_bound_cell(ObjectDB::get_instance<MultiMeshInstance3D>(id));
		}
		constexpr uint32_t MOTION_BOUND_SWEEP = 256;
		for (uint32_t i = 0; i < MOTION_BOUND_SWEEP && !motion_bound_sweep.is_empty(); i++) {
			_motion_bound_cell(ObjectDB::get_instance<MultiMeshInstance3D>(motion_bound_sweep[motion_bound_sweep.size() - 1]));
			motion_bound_sweep.remove_at_unordered(motion_bound_sweep.size() - 1);
		}
	}
	motion_bound_cells.clear();
}

void VegetationField3D::_motion_bound_cell(MultiMeshInstance3D *p_cell) {
	if (!p_cell || p_cell->get_parent() != this) {
		return;
	}
	perf_feature_add(PERF_PLANT_CELLS_BOUNDED, 1);
	const String name = p_cell->get_name();
	if (!name.begins_with("Plants") && !name.ends_with("_Near")) {
		return; // far volumes and impostors do not sway
	}
	const Ref<MultiMesh> mm = p_cell->get_multimesh();
	const Ref<Mesh> mesh = mm.is_valid() ? mm->get_mesh() : Ref<Mesh>();
	if (mesh.is_null() || mm->get_bones_per_instance() > 1) {
		return; // Rigged trees: TreeWind3D bounds them from their poses (_publish_motion_bounds()).
	}
	const float *offset = motion_offsets.getptr(mesh->get_instance_id());
	if (!offset) {
		// Crown hulls (TreeGenerator::_crown_hull(), a StandardMaterial3D) never sway: bound 0. get_bend_bounds()
		// would give them the defaults' bend (no ShaderMaterial to read), larger than needed but never too small.
		// Impostor cells lean (VegetationMotionBound::mesh_offset()).
		const bool still = name.begins_with("PlantsHull");
		const float bound = still ? 0.0f : VegetationMotionBound::mesh_offset(mesh, motion_bound_speed);
		offset = &motion_offsets.insert(mesh->get_instance_id(), bound)->value;
	}
	// The cell's largest record scale: its lod_record_scale is set to it when the cell is made (_lod_scale()).
	const float scale = p_cell->get_lod_record_scale();
	bool valid = false;
	const float current = p_cell->get(SNAME("vertex_motion_bound"), &valid);
	if (!valid) {
		return; // a build without the motion bound API
	}
	VegetationMotionBound::set_bound(p_cell, VegetationMotionBound::settle(current, *offset * scale));
	if (!p_cell->is_in_group(VegetationMotionBound::pressable_group())) {
		p_cell->add_to_group(VegetationMotionBound::pressable_group());
	}
}

// Every cell of plants joins the field here: its motion bound is set in the next step.
void VegetationField3D::_add_cell(MultiMeshInstance3D *p_cell) {
	add_child(p_cell, false, INTERNAL_MODE_BACK);
	if (!Engine::get_singleton()->is_editor_hint()) {
		motion_bound_cells.push_back(p_cell->get_instance_id());
	}
}

void VegetationField3D::_contact_trample_step(double p_delta) {
	bool grass = false;
	for (Node *n : get_tree()->get_nodes_in_group(SNAME("grass_trample_field"))) {
		if (GrassField3D *g = Object::cast_to<GrassField3D>(n)) {
			grass = grass || g->is_trample_enabled();
		}
	}
	if (grass) {
		if (contact_trample_owner == this) {
			contact_trample.release();
			contact_trample_owner = nullptr;
		}
		return;
	}
	if (contact_trample_owner == nullptr) {
		contact_trample_owner = this;
	}
	if (contact_trample_owner != this) {
		return;
	}
	Viewport *vp = get_viewport();
	Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	const Vector3 center = cam ? cam->get_global_position() : get_global_position();
	TerrainDataMap3D *map = Object::cast_to<TerrainDataMap3D>(get_node_or_null(data_map));
	if (map && !map->is_baked()) {
		map = nullptr;
	}
	const float base = get_global_position().y;
	// Plants up to about 1.5 m (the vegetation's band; taller shrubs are rigged and bend through TreeWind3D).
	contact_trample.step(get_tree(), center, p_delta, 1.5f, [&](const Vector3 &p) { return map ? map->get_height_at(p) : base; });
}

void VegetationField3D::set_biome(const Ref<Biome> &p_biome) {
	const Callable cb = callable_mp(this, &VegetationField3D::_on_biome_changed);
	if (biome.is_valid() && biome->is_connected(CoreStringName(changed), cb)) {
		biome->disconnect(CoreStringName(changed), cb);
	}
	biome = p_biome;
	if (biome.is_valid()) {
		biome->connect(CoreStringName(changed), cb);
	}
	_update_bark_detail();
}

// The biome's species or its mix changed (Biome.mix, SpeciesMix): a placed field places its plants again, a
// streaming one from scratch with the new list. A field not placed yet waits for its own populate.
void VegetationField3D::_on_biome_changed() {
	if (!is_inside_tree() || (Engine::get_singleton()->is_editor_hint() && !editor_preview)) {
		return;
	}
	if (streaming) {
		if (stream_setup_valid) {
			_clear_generated();
		}
	} else if (plant_count > 0) {
		if (_edit_note()) {
			_edit_quiet_check(); // placed once the edits stop
		} else {
			queue_populate();
		}
	}
	_update_bark_detail();
}

void VegetationField3D::set_bark_detail(bool p_enabled) {
	bark_detail = p_enabled;
	_update_bark_detail();
}

Node *VegetationField3D::get_bark_detail_node() const {
	return Object::cast_to<Node>(ObjectDB::get_instance(bark_detail_node));
}

// The close-up bark on this field's trunks: a BarkDetail3D made once a species has trunks (tree_colliders), as an
// internal child (not saved with the scene) following this field and the camera; gone when switched off. A scene
// that adds its own BarkDetail3D under the field keeps it, and none is made.
void VegetationField3D::_update_bark_detail() {
	if (!is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Node *existing = get_bark_detail_node();
	bool want = bark_detail && biome.is_valid();
	if (want) {
		for (int i = 0; i < get_child_count(false); i++) {
			if (Object::cast_to<BarkDetail3D>(get_child(i, false))) {
				want = false; // The scene's own.
			}
		}
	}
	if (want) {
		bool trunks = false;
		const TypedArray<PlantSpecies> list = biome->get_species();
		for (int i = 0; i < list.size() && !trunks; i++) {
			const Ref<PlantSpecies> sp = list[i];
			if (sp.is_null()) {
				continue;
			}
			const TypedArray<Mesh> meshes = sp->get_meshes();
			for (int m = 0; m < meshes.size() && !trunks; m++) {
				const Ref<Mesh> mesh = meshes[m];
				trunks = mesh.is_valid() && mesh->has_meta(SNAME("tree_colliders"));
			}
		}
		want = trunks;
	}
	if (want && !existing) {
		BarkDetail3D *bd = memnew(BarkDetail3D);
		bd->set_name("BarkDetail");
		add_child(bd, false, INTERNAL_MODE_BACK);
		bd->set_vegetation(bd->get_path_to(this));
		bark_detail_node = bd->get_instance_id();
	} else if (!want && existing && !bark_detail) {
		existing->queue_free();
		bark_detail_node = ObjectID();
	}
}

void VegetationField3D::set_data_map(const NodePath &p_path) {
	data_map = p_path;
}

void VegetationField3D::set_tile_size(float p_size) {
	tile_size = MAX(p_size, 1.0f);
	patterns.clear();
}

void VegetationField3D::set_seed(int p_seed) {
	seed = p_seed;
	patterns.clear();
}

void VegetationField3D::set_populate_on_ready(bool p_enable) {
	populate_on_ready = p_enable;
}

void VegetationField3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_crop_fields_changed"), &VegetationField3D::_on_crop_fields_changed);
	ClassDB::bind_method(D_METHOD("get_contact_trample_at", "position"), &VegetationField3D::get_contact_trample_at);
	ClassDB::bind_method(D_METHOD("set_biome", "biome"), &VegetationField3D::set_biome);
	ClassDB::bind_method(D_METHOD("get_biome"), &VegetationField3D::get_biome);
	ClassDB::bind_method(D_METHOD("set_data_map", "path"), &VegetationField3D::set_data_map);
	ClassDB::bind_method(D_METHOD("get_data_map"), &VegetationField3D::get_data_map);
	ClassDB::bind_method(D_METHOD("set_density_mask", "mask"), &VegetationField3D::set_density_mask);
	ClassDB::bind_method(D_METHOD("set_plant_survey", "survey"), &VegetationField3D::set_plant_survey);
	ClassDB::bind_method(D_METHOD("get_plant_survey"), &VegetationField3D::get_plant_survey);
	ClassDB::bind_method(D_METHOD("notify_density_mask_changed", "area"), &VegetationField3D::notify_density_mask_changed, DEFVAL(Rect2()));
	ClassDB::bind_method(D_METHOD("get_density_mask"), &VegetationField3D::get_density_mask);
	ClassDB::bind_method(D_METHOD("set_density_mask_rect", "rect"), &VegetationField3D::set_density_mask_rect);
	ClassDB::bind_method(D_METHOD("set_biome_map", "map"), &VegetationField3D::set_biome_map);
	ClassDB::bind_method(D_METHOD("get_biome_map"), &VegetationField3D::get_biome_map);
	ClassDB::bind_method(D_METHOD("set_biome_map_rect", "rect"), &VegetationField3D::set_biome_map_rect);
	ClassDB::bind_method(D_METHOD("get_biome_map_rect"), &VegetationField3D::get_biome_map_rect);
	ClassDB::bind_method(D_METHOD("set_biome_channel", "channel"), &VegetationField3D::set_biome_channel);
	ClassDB::bind_method(D_METHOD("get_biome_channel"), &VegetationField3D::get_biome_channel);
	ClassDB::bind_method(D_METHOD("notify_biome_map_changed", "area"), &VegetationField3D::notify_biome_map_changed, DEFVAL(Rect2()));
	ClassDB::bind_method(D_METHOD("get_biome_share_at", "position"), &VegetationField3D::get_biome_share_at);
	ClassDB::bind_method(D_METHOD("get_density_mask_rect"), &VegetationField3D::get_density_mask_rect);
	ClassDB::bind_method(D_METHOD("set_obstacles", "obstacles"), &VegetationField3D::set_obstacles);
	ClassDB::bind_method(D_METHOD("set_rock_field", "path"), &VegetationField3D::set_rock_field);
	ClassDB::bind_method(D_METHOD("get_rock_field"), &VegetationField3D::get_rock_field);
	ClassDB::bind_method(D_METHOD("set_rock_obstacle_min", "size"), &VegetationField3D::set_rock_obstacle_min);
	ClassDB::bind_method(D_METHOD("set_climate_bare", "enabled"), &VegetationField3D::set_climate_bare);
	ClassDB::bind_method(D_METHOD("set_flower_drifts", "enabled"), &VegetationField3D::set_flower_drifts);
	ClassDB::bind_method(D_METHOD("is_flower_drifts"), &VegetationField3D::is_flower_drifts);
	ClassDB::bind_method(D_METHOD("is_climate_bare"), &VegetationField3D::is_climate_bare);
	ClassDB::bind_method(D_METHOD("get_rock_obstacle_min"), &VegetationField3D::get_rock_obstacle_min);
	ClassDB::bind_method(D_METHOD("set_rock_footprint_max", "radius"), &VegetationField3D::set_rock_footprint_max);
	ClassDB::bind_method(D_METHOD("get_rock_footprint_max"), &VegetationField3D::get_rock_footprint_max);
	ClassDB::bind_method(D_METHOD("get_rock_chunk_count"), &VegetationField3D::get_rock_chunk_count);
	ClassDB::bind_method(D_METHOD("set_paths", "paths"), &VegetationField3D::set_paths);
	ClassDB::bind_method(D_METHOD("get_paths"), &VegetationField3D::get_paths);
	ClassDB::bind_method(D_METHOD("get_path_passes_at", "position"), &VegetationField3D::get_path_passes_at);
	ClassDB::bind_method(D_METHOD("sample_lateral_cover", "position"), &VegetationField3D::sample_lateral_cover);
	ClassDB::bind_method(D_METHOD("get_obstacles"), &VegetationField3D::get_obstacles);
	ClassDB::bind_method(D_METHOD("set_stone_tops", "tops"), &VegetationField3D::set_stone_tops);
	ClassDB::bind_method(D_METHOD("get_stone_tops"), &VegetationField3D::get_stone_tops);
	ClassDB::bind_method(D_METHOD("set_stone_top_normals", "normals"), &VegetationField3D::set_stone_top_normals);
	ClassDB::bind_method(D_METHOD("get_stone_top_normals"), &VegetationField3D::get_stone_top_normals);
	ClassDB::bind_method(D_METHOD("set_canopy_field", "path"), &VegetationField3D::set_canopy_field);
	ClassDB::bind_method(D_METHOD("get_canopy_field"), &VegetationField3D::get_canopy_field);
	ClassDB::bind_method(D_METHOD("set_litter_wind", "wind"), &VegetationField3D::set_litter_wind);
	ClassDB::bind_method(D_METHOD("get_litter_wind"), &VegetationField3D::get_litter_wind);
	ClassDB::bind_method(D_METHOD("set_spring_pools", "path"), &VegetationField3D::set_spring_pools);
	ClassDB::bind_method(D_METHOD("get_spring_pools"), &VegetationField3D::get_spring_pools);
	ClassDB::bind_method(D_METHOD("set_weather_map", "path"), &VegetationField3D::set_weather_map);
	ClassDB::bind_method(D_METHOD("get_weather_map"), &VegetationField3D::get_weather_map);
	ClassDB::bind_method(D_METHOD("set_tile_size", "size"), &VegetationField3D::set_tile_size);
	ClassDB::bind_method(D_METHOD("get_tile_size"), &VegetationField3D::get_tile_size);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &VegetationField3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &VegetationField3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_populate_on_ready", "enable"), &VegetationField3D::set_populate_on_ready);
	ClassDB::bind_method(D_METHOD("is_populate_on_ready"), &VegetationField3D::is_populate_on_ready);
	ClassDB::bind_method(D_METHOD("populate"), &VegetationField3D::populate);
	ClassDB::bind_method(D_METHOD("set_editor_preview", "enable"), &VegetationField3D::set_editor_preview);
	ClassDB::bind_method(D_METHOD("is_editor_preview"), &VegetationField3D::is_editor_preview);
	ClassDB::bind_method(D_METHOD("get_populate_button"), &VegetationField3D::get_populate_button);
	ClassDB::bind_method(D_METHOD("get_clear_button"), &VegetationField3D::get_clear_button);
	ClassDB::bind_method(D_METHOD("queue_populate"), &VegetationField3D::queue_populate);
	ClassDB::bind_method(D_METHOD("clear"), &VegetationField3D::clear);
	ClassDB::bind_method(D_METHOD("get_plant_count"), &VegetationField3D::get_plant_count);
	ClassDB::bind_method(D_METHOD("get_stream_pending"), &VegetationField3D::get_stream_pending);
	ClassDB::bind_method(D_METHOD("get_near_waiting"), &VegetationField3D::get_near_waiting);
	ClassDB::bind_method(D_METHOD("get_populate_time_msec"), &VegetationField3D::get_populate_time_msec);
	ClassDB::bind_method(D_METHOD("get_placements", "species"), &VegetationField3D::get_placements);
	ClassDB::bind_method(D_METHOD("get_flood_replaced_tiles"), &VegetationField3D::get_flood_replaced_tiles);
	ClassDB::bind_method(D_METHOD("get_trunks_near", "center", "radius", "height"), &VegetationField3D::get_trunks_near, DEFVAL(4.0f));
	ClassDB::bind_method(D_METHOD("get_deadwood_count"), &VegetationField3D::get_deadwood_count);
	ClassDB::bind_method(D_METHOD("get_crowns_in", "rect"), &VegetationField3D::get_crowns_in);
	ClassDB::bind_method(D_METHOD("get_deadwood_at", "global_position", "reach", "min_radius"), &VegetationField3D::get_deadwood_at, DEFVAL(0.0f), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("get_sward_shade_at", "global_position"), &VegetationField3D::get_sward_shade_at);
	ClassDB::bind_method(D_METHOD("get_sward_litter_at", "global_position"), &VegetationField3D::get_sward_litter_at);
	ClassDB::bind_static_method("VegetationField3D", D_METHOD("get_near_radius"), &VegetationField3D::get_near_radius);
	ClassDB::bind_method(D_METHOD("get_crowns_near", "position", "radius"), &VegetationField3D::get_crowns_near);
	ClassDB::bind_method(D_METHOD("get_shade_at", "global_position"), &VegetationField3D::get_shade_at);
	ClassDB::bind_method(D_METHOD("get_light_at", "global_position"), &VegetationField3D::get_light_at);
	ClassDB::bind_method(D_METHOD("get_stand_shade_at", "global_position"), &VegetationField3D::get_stand_shade_at);
	ClassDB::bind_static_method("VegetationField3D", D_METHOD("get_floor_shader_code"), &VegetationField3D::get_floor_shader_code);
	ClassDB::bind_static_method("VegetationField3D", D_METHOD("load_floor_scans", "dir"), &VegetationField3D::load_floor_scans);
	ClassDB::bind_static_method("VegetationField3D", D_METHOD("make_game_trails", "data_map", "area", "goals", "options"), &VegetationField3D::make_game_trails, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("set_forest_floor_enabled", "enabled"), &VegetationField3D::set_forest_floor_enabled);
	ClassDB::bind_method(D_METHOD("is_forest_floor_enabled"), &VegetationField3D::is_forest_floor_enabled);
	ClassDB::bind_method(D_METHOD("get_conifer_at", "global_position"), &VegetationField3D::get_conifer_at);
	ClassDB::bind_method(D_METHOD("get_litter_at", "global_position"), &VegetationField3D::get_litter_at);
	ClassDB::bind_method(D_METHOD("get_litter_drift_at", "global_position"), &VegetationField3D::get_litter_drift_at);
	ClassDB::bind_method(D_METHOD("get_spring_wetness_at", "global_position"), &VegetationField3D::get_spring_wetness_at);
	ClassDB::bind_method(D_METHOD("get_springs"), &VegetationField3D::get_springs);
	ClassDB::bind_method(D_METHOD("add_canopy_loss", "xz", "radius", "keep"), &VegetationField3D::add_canopy_loss, DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("get_canopy_losses"), &VegetationField3D::get_canopy_losses);
	ClassDB::bind_method(D_METHOD("clear_canopy_losses"), &VegetationField3D::clear_canopy_losses);
	ClassDB::bind_method(D_METHOD("add_plant_removal", "position", "radius", "species"), &VegetationField3D::add_plant_removal, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_plant_removals"), &VegetationField3D::get_plant_removals);
	ClassDB::bind_method(D_METHOD("clear_plant_removals"), &VegetationField3D::clear_plant_removals);
	ClassDB::bind_method(D_METHOD("get_instances_near", "species", "position", "radius"), &VegetationField3D::get_instances_near);
	ClassDB::bind_method(D_METHOD("set_cover_map_enabled", "enable"), &VegetationField3D::set_cover_map_enabled);
	ClassDB::bind_method(D_METHOD("is_cover_map_enabled"), &VegetationField3D::is_cover_map_enabled);
	ClassDB::bind_method(D_METHOD("set_cover_grass", "path"), &VegetationField3D::set_cover_grass);
	ClassDB::bind_method(D_METHOD("get_cover_grass"), &VegetationField3D::get_cover_grass);
	ClassDB::bind_method(D_METHOD("set_cover_grass_layers", "paths"), &VegetationField3D::set_cover_grass_layers);
	ClassDB::bind_method(D_METHOD("get_cover_grass_layers"), &VegetationField3D::get_cover_grass_layers);
	ClassDB::bind_method(D_METHOD("set_cover_cell", "cell"), &VegetationField3D::set_cover_cell);
	ClassDB::bind_method(D_METHOD("set_canopy_map_enabled", "enable"), &VegetationField3D::set_canopy_map_enabled);
	ClassDB::bind_method(D_METHOD("is_canopy_map_enabled"), &VegetationField3D::is_canopy_map_enabled);
	ClassDB::bind_method(D_METHOD("set_canopy_cell", "cell"), &VegetationField3D::set_canopy_cell);
	ClassDB::bind_method(D_METHOD("get_canopy_cell"), &VegetationField3D::get_canopy_cell);
	ClassDB::bind_method(D_METHOD("get_canopy_texture"), &VegetationField3D::get_canopy_texture);
	ClassDB::bind_method(D_METHOD("get_canopy_color_texture"), &VegetationField3D::get_canopy_color_texture);
	ClassDB::bind_method(D_METHOD("get_canopy_rect"), &VegetationField3D::get_canopy_rect);
	ClassDB::bind_method(D_METHOD("get_tree_reach"), &VegetationField3D::get_tree_reach);
	ClassDB::bind_method(D_METHOD("set_far_trees", "enable"), &VegetationField3D::set_far_trees);
	ClassDB::bind_method(D_METHOD("is_far_trees"), &VegetationField3D::is_far_trees);
	ClassDB::bind_method(D_METHOD("set_far_trees_range", "range"), &VegetationField3D::set_far_trees_range);
	ClassDB::bind_method(D_METHOD("get_far_trees_range"), &VegetationField3D::get_far_trees_range);
	ClassDB::bind_method(D_METHOD("get_far_tree_count"), &VegetationField3D::get_far_tree_count);
	ClassDB::bind_method(D_METHOD("get_far_tree_skyline_count"), &VegetationField3D::get_far_tree_skyline_count);
	ClassDB::bind_method(D_METHOD("get_canopy_at", "position"), &VegetationField3D::get_canopy_at);
	ClassDB::bind_method(D_METHOD("set_far_volume", "enabled"), &VegetationField3D::set_far_volume);
	ClassDB::bind_method(D_METHOD("set_bark_detail", "enabled"), &VegetationField3D::set_bark_detail);
	ClassDB::bind_method(D_METHOD("is_bark_detail"), &VegetationField3D::is_bark_detail);
	ClassDB::bind_method(D_METHOD("get_bark_detail_node"), &VegetationField3D::get_bark_detail_node);
	ClassDB::bind_method(D_METHOD("set_far_match_view", "enabled"), &VegetationField3D::set_far_match_view);
	ClassDB::bind_method(D_METHOD("is_far_match_view"), &VegetationField3D::is_far_match_view);
	ClassDB::bind_method(D_METHOD("get_far_shade"), &VegetationField3D::get_far_shade);
	ClassDB::bind_method(D_METHOD("get_far_match_stats"), &VegetationField3D::get_far_match_stats);
	ClassDB::bind_method(D_METHOD("is_far_volume"), &VegetationField3D::is_far_volume);
	ClassDB::bind_method(D_METHOD("set_far_volume_range", "range"), &VegetationField3D::set_far_volume_range);
	ClassDB::bind_method(D_METHOD("get_far_volume_range"), &VegetationField3D::get_far_volume_range);
	ClassDB::bind_method(D_METHOD("set_far_shell", "enabled"), &VegetationField3D::set_far_shell);
	ClassDB::bind_method(D_METHOD("is_far_shell"), &VegetationField3D::is_far_shell);
	ClassDB::bind_method(D_METHOD("set_far_shell_range", "range"), &VegetationField3D::set_far_shell_range);
	ClassDB::bind_method(D_METHOD("get_far_shell_range"), &VegetationField3D::get_far_shell_range);
	ClassDB::bind_method(D_METHOD("set_far_shell_clumps", "enabled"), &VegetationField3D::set_far_shell_clumps);
	ClassDB::bind_method(D_METHOD("is_far_shell_clumps"), &VegetationField3D::is_far_shell_clumps);
	ClassDB::bind_method(D_METHOD("get_far_shell_column_count"), &VegetationField3D::get_far_shell_column_count);
	ClassDB::bind_method(D_METHOD("set_far_reach", "reach"), &VegetationField3D::set_far_reach);
	ClassDB::bind_method(D_METHOD("get_far_reach"), &VegetationField3D::get_far_reach);
	ClassDB::bind_method(D_METHOD("set_detail_reach", "enabled"), &VegetationField3D::set_detail_reach);
	ClassDB::bind_method(D_METHOD("get_detail_reach"), &VegetationField3D::get_detail_reach);
	ClassDB::bind_method(D_METHOD("set_detail_pixels", "pixels"), &VegetationField3D::set_detail_pixels);
	ClassDB::bind_method(D_METHOD("get_detail_pixels"), &VegetationField3D::get_detail_pixels);
	ClassDB::bind_method(D_METHOD("set_detail_reference_height", "height"), &VegetationField3D::set_detail_reference_height);
	ClassDB::bind_method(D_METHOD("get_detail_reference_height"), &VegetationField3D::get_detail_reference_height);
	ClassDB::bind_method(D_METHOD("set_detail_max_range", "range"), &VegetationField3D::set_detail_max_range);
	ClassDB::bind_method(D_METHOD("get_detail_max_range"), &VegetationField3D::get_detail_max_range);
	ClassDB::bind_method(D_METHOD("get_species_range", "species"), &VegetationField3D::get_species_range);
	ClassDB::bind_method(D_METHOD("set_far_volume_cell", "cell"), &VegetationField3D::set_far_volume_cell);
	ClassDB::bind_method(D_METHOD("get_far_volume_cell"), &VegetationField3D::get_far_volume_cell);
	ClassDB::bind_method(D_METHOD("get_cover_cell"), &VegetationField3D::get_cover_cell);
	ClassDB::bind_method(D_METHOD("get_cover_texture"), &VegetationField3D::get_cover_texture);
	ClassDB::bind_method(D_METHOD("set_streaming", "enable"), &VegetationField3D::set_streaming);
	ClassDB::bind_method(D_METHOD("is_streaming"), &VegetationField3D::is_streaming);
	ClassDB::bind_method(D_METHOD("set_stream_target", "path"), &VegetationField3D::set_stream_target);
	ClassDB::bind_method(D_METHOD("get_stream_target"), &VegetationField3D::get_stream_target);
	ClassDB::bind_method(D_METHOD("set_stream_radius", "radius"), &VegetationField3D::set_stream_radius);
	ClassDB::bind_method(D_METHOD("get_stream_radius"), &VegetationField3D::get_stream_radius);
	ClassDB::bind_method(D_METHOD("set_stream_budget_msec", "msec"), &VegetationField3D::set_stream_budget_msec);
	ClassDB::bind_method(D_METHOD("set_draw_block_size", "size"), &VegetationField3D::set_draw_block_size);
	ClassDB::bind_method(D_METHOD("get_stream_frame_stats"), &VegetationField3D::get_stream_frame_stats);
	ClassDB::bind_method(D_METHOD("get_draw_block_size"), &VegetationField3D::get_draw_block_size);
	ClassDB::bind_method(D_METHOD("get_stream_budget_msec"), &VegetationField3D::get_stream_budget_msec);
	ClassDB::bind_method(D_METHOD("set_stream_maps_radius", "radius"), &VegetationField3D::set_stream_maps_radius);
	ClassDB::bind_method(D_METHOD("get_stream_maps_radius"), &VegetationField3D::get_stream_maps_radius);
	ClassDB::bind_method(D_METHOD("get_stream_tiles"), &VegetationField3D::get_stream_tiles);
	ClassDB::bind_method(D_METHOD("get_stream_ground_stats"), &VegetationField3D::get_stream_ground_stats);
	ClassDB::bind_method(D_METHOD("get_stream_tile_count"), &VegetationField3D::get_stream_tile_count);
	ClassDB::bind_method(D_METHOD("is_stream_idle"), &VegetationField3D::is_stream_idle);
	ClassDB::bind_method(D_METHOD("set_still_shot", "enabled"), &VegetationField3D::set_still_shot);
	ClassDB::bind_method(D_METHOD("is_still_shot"), &VegetationField3D::is_still_shot);
	ClassDB::bind_method(D_METHOD("is_still_frozen"), &VegetationField3D::is_still_frozen);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "still_shot"), "set_still_shot", "is_still_shot");
	ClassDB::bind_method(D_METHOD("get_stream_stats"), &VegetationField3D::get_stream_stats);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editor_preview"), "set_editor_preview", "is_editor_preview");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "populate_button", PROPERTY_HINT_TOOL_BUTTON, "Populate,Reload", PROPERTY_USAGE_EDITOR), "", "get_populate_button");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "clear_button", PROPERTY_HINT_TOOL_BUTTON, "Clear,Clear", PROPERTY_USAGE_EDITOR), "", "get_clear_button");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "biome", PROPERTY_HINT_RESOURCE_TYPE, "Biome"), "set_biome", "get_biome");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "data_map", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "TerrainDataMap3D"), "set_data_map", "get_data_map");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "litter_wind"), "set_litter_wind", "get_litter_wind");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "spring_pools", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "OasisSprings3D"), "set_spring_pools", "get_spring_pools");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "weather_map", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WeatherMap3D"), "set_weather_map", "get_weather_map");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "canopy_field", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "VegetationField3D"), "set_canopy_field", "get_canopy_field");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "forest_floor_enabled"), "set_forest_floor_enabled", "is_forest_floor_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "density_mask", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_density_mask", "get_density_mask");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "plant_survey", PROPERTY_HINT_RESOURCE_TYPE, "PlantSurvey"), "set_plant_survey", "get_plant_survey");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "density_mask_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_density_mask_rect", "get_density_mask_rect");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "biome_map", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_biome_map", "get_biome_map");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "biome_map_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_biome_map_rect", "get_biome_map_rect");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "biome_channel", PROPERTY_HINT_ENUM, "None:-1,Red:0,Green:1,Blue:2,Alpha:3"), "set_biome_channel", "get_biome_channel");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR4_ARRAY, "obstacles"), "set_obstacles", "get_obstacles");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "rock_field", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "RockField3D"), "set_rock_field", "get_rock_field");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rock_obstacle_min", PROPERTY_HINT_RANGE, "0,4,0.05,suffix:m"), "set_rock_obstacle_min", "get_rock_obstacle_min");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "climate_bare"), "set_climate_bare", "is_climate_bare");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flower_drifts"), "set_flower_drifts", "is_flower_drifts");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rock_footprint_max", PROPERTY_HINT_RANGE, "0,128,0.5,suffix:m"), "set_rock_footprint_max", "get_rock_footprint_max");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "paths", PROPERTY_HINT_ARRAY_TYPE, "Dictionary"), "set_paths", "get_paths");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR4_ARRAY, "stone_tops"), "set_stone_tops", "get_stone_tops");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "stone_top_normals"), "set_stone_top_normals", "get_stone_top_normals");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_size", PROPERTY_HINT_RANGE, "1,256,1,or_greater,suffix:m"), "set_tile_size", "get_tile_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "populate_on_ready"), "set_populate_on_ready", "is_populate_on_ready");

	ADD_GROUP("Cover map", "cover_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cover_map_enabled"), "set_cover_map_enabled", "is_cover_map_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "cover_grass", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "GrassField3D"), "set_cover_grass", "get_cover_grass");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "cover_grass_layers", PROPERTY_HINT_ARRAY_TYPE, vformat("%s/%s:%s", Variant::NODE_PATH, PROPERTY_HINT_NODE_PATH_VALID_TYPES, "GrassField3D")), "set_cover_grass_layers", "get_cover_grass_layers");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cover_cell", PROPERTY_HINT_RANGE, "0.5,64,0.5,suffix:m"), "set_cover_cell", "get_cover_cell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "canopy_map_enabled"), "set_canopy_map_enabled", "is_canopy_map_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "canopy_cell", PROPERTY_HINT_RANGE, "4,512,1,suffix:m"), "set_canopy_cell", "get_canopy_cell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_match_view"), "set_far_match_view", "is_far_match_view");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bark_detail"), "set_bark_detail", "is_bark_detail");
	ADD_GROUP("Far volume", "far_volume");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_volume"), "set_far_volume", "is_far_volume");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_volume_range", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m"), "set_far_volume_range", "get_far_volume_range");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_shell"), "set_far_shell", "is_far_shell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_trees"), "set_far_trees", "is_far_trees");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_trees_range", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:m"), "set_far_trees_range", "get_far_trees_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_shell_range", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:m"), "set_far_shell_range", "get_far_shell_range");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_shell_clumps"), "set_far_shell_clumps", "is_far_shell_clumps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_reach", PROPERTY_HINT_RANGE, "1,8,0.1"), "set_far_reach", "get_far_reach");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "detail_reach"), "set_detail_reach", "get_detail_reach");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_pixels", PROPERTY_HINT_RANGE, "0.25,16,0.25,suffix:px"), "set_detail_pixels", "get_detail_pixels");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "detail_reference_height", PROPERTY_HINT_RANGE, "0,4320,1,suffix:px"), "set_detail_reference_height", "get_detail_reference_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_max_range", PROPERTY_HINT_RANGE, "0,200,0.5,or_greater,suffix:m"), "set_detail_max_range", "get_detail_max_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_volume_cell", PROPERTY_HINT_RANGE, "0.05,4,0.01,suffix:m"), "set_far_volume_cell", "get_far_volume_cell");
	ADD_GROUP("Streaming", "stream");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "streaming"), "set_streaming", "is_streaming");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "stream_target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_stream_target", "get_stream_target");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_radius", PROPERTY_HINT_RANGE, "16,4096,1,or_greater,suffix:m"), "set_stream_radius", "get_stream_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_budget_msec", PROPERTY_HINT_RANGE, "0.1,16,0.1,suffix:ms"), "set_stream_budget_msec", "get_stream_budget_msec");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "draw_block_size", PROPERTY_HINT_RANGE, "0,256,1,or_greater,suffix:m"), "set_draw_block_size", "get_draw_block_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_maps_radius", PROPERTY_HINT_RANGE, "8,1024,1,or_greater,suffix:m"), "set_stream_maps_radius", "get_stream_maps_radius");

	ADD_SIGNAL(MethodInfo("populated"));
}
