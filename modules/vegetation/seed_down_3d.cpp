/**************************************************************************/
/*  seed_down_3d.cpp                                                      */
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

#include "seed_down_3d.h"

#include "drawn_bounds.h"
#include "plant_generator.h"
#include "plant_species.h"
#include "vegetation_field_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "modules/world/drawn_pixel.h"
#include "modules/world/world_contracts.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/material.h"
#include "servers/rendering/rendering_server.h"

// Falling speeds in still air, dry, pappus open. The dandelion's is measured: 0.391 m/s for a 0.63 mg diaspore
// with a 13.8 mm pappus of about 100 bristles (Cummins et al. 2018, Nature 562, drop tests). Thistledown and
// willowherb fluff are scaled from it by their larger, lighter-loaded plumes: estimates, no measured value found.
float SeedDown3D::_fall_speed(int p_kind) {
	switch (p_kind) {
		case KIND_THISTLE:
			return 0.3f;
		case KIND_WILLOWHERB:
			return 0.25f;
		default:
			return 0.391f;
	}
}

int SeedDown3D::_kind_of(int p_preset) {
	switch (p_preset) {
		case PlantGenerator::PRESET_DANDELION:
			return KIND_DANDELION;
		case PlantGenerator::PRESET_THISTLE:
			return KIND_THISTLE;
		case PlantGenerator::PRESET_FIREWEED:
			return KIND_WILLOWHERB;
		default:
			return -1;
	}
}

SeedDown3D::SeedDown3D() {
	seeds.resize(max_seeds);
}

Vector3 SeedDown3D::_camera_position() const {
	if (is_inside_tree() && get_viewport() && get_viewport()->get_camera_3d()) {
		return get_viewport()->get_camera_3d()->get_global_position();
	}
	return is_inside_tree() ? get_global_position() : Vector3();
}

float SeedDown3D::_ground_at(const Vector3 &p_p) const {
	const WorldWeather *wm = WorldContracts::weather();
	if (wm->has_provider()) {
		return wm->ground_height_at(p_p);
	}
	return is_inside_tree() ? float(get_global_position().y) : 0.0f;
}

// The heads near the camera that can be in seed: the scene's fields' species of the plumed presets (meta
// plant_preset), each placement a head at its plant's top. Read again every 2 s.
void SeedDown3D::_refresh_sources(const Vector3 &p_camera) {
	sources.clear();
	if (!is_inside_tree()) {
		return;
	}
	const Vector<Node *> found = get_tree()->get_nodes_in_group(SNAME("_vegetation_fields"));
	const float r2 = range * range;
	for (int f = 0; f < found.size(); f++) {
		VegetationField3D *vf = Object::cast_to<VegetationField3D>(found[f]);
		if (!vf || vf->get_biome().is_null()) {
			continue;
		}
		const TypedArray<PlantSpecies> species = vf->get_biome()->get_species();
		for (int i = 0; i < species.size(); i++) {
			const Ref<PlantSpecies> sp = species[i];
			if (sp.is_null() || !sp->has_meta("plant_preset")) {
				continue;
			}
			const int preset = sp->get_meta("plant_preset");
			const int kind = _kind_of(preset);
			if (kind < 0) {
				continue;
			}
			float top = 0.3f;
			const TypedArray<Mesh> m = sp->get_meshes();
			if (m.size() > 0 && Ref<Mesh>(m[0]).is_valid()) {
				top = MAX(float(Ref<Mesh>(m[0])->get_aabb().get_end().y) * 0.9f, 0.05f);
			}
			const PackedVector3Array at = vf->get_placements(i);
			for (int k = 0; k < at.size(); k++) {
				if (at[k].distance_squared_to(p_camera) > r2) {
					continue;
				}
				Source s;
				s.p = at[k] + Vector3(0, top, 0);
				s.kind = uint8_t(kind);
				s.preset = preset;
				sources.push_back(s);
			}
		}
	}
}

// Release: a head in seed loses its seeds to the wind's drag on the open pappus. Dry diaspores come off more
// readily than wet ones (closed pappus: 24% of dry and 50% of wet ones stayed on the head at 9.8 m/s, Seale et al.
// 2022, eLife 11:e81962), and rain stops it. The rate rises from a light breeze to a strong one; release_rate
// (seeds a second a head at full) and the 2-10 m/s ramp are estimates.
void SeedDown3D::_release(const Vector3 &p_camera, float p_delta, const WorldWeather *p_weather) {
	if (sources.is_empty() || release_rate <= 0.0f) {
		return;
	}
	const Dictionary season = p_weather->season_at(p_camera);
	const int day = int(season.get("day_of_year", -1));
	if (day != share_day) {
		share_day = day;
		seed_share.clear();
	}
	// A sample of heads each step; each stands for its share of all of them.
	const int n = int(sources.size());
	const int tries = MIN(n, 48);
	const float per = float(n) / float(tries);
	for (int t = 0; t < tries; t++) {
		const Source &s = sources[rng.rand() % uint32_t(n)];
		float *share = seed_share.getptr(s.preset);
		if (!share) {
			seed_share.insert(s.preset, season.is_empty() ? 0.0f : float(PlantGenerator::get_bloom_shares(PlantGenerator::Preset(s.preset), season).z));
			share = seed_share.getptr(s.preset);
		}
		if (*share <= 0.0f) {
			continue;
		}
		const Vector3 w = p_weather->wind_at(s.p, MAX(float(s.p.y - _ground_at(s.p)), 0.1f));
		const float u = Vector2(w.x, w.z).length();
		const float pull = Math::smoothstep(2.0f, 10.0f, u);
		if (pull <= 0.0f) {
			continue;
		}
		const float wet = CLAMP(p_weather->surface_wetness_at(s.p), 0.0f, 1.0f);
		const float rain = p_weather->rainfall_at(s.p) > 0.2f ? 0.1f : 1.0f;
		const float rate = release_rate * *share * pull * Math::lerp(1.0f, 0.5f, wet) * rain * per;
		float expect = rate * p_delta;
		while (expect > 0.0f) {
			if (rng.randf() < MIN(expect, 1.0f)) {
				const float draw_1 = rng.randf();
				const float draw_2 = rng.randf();
				const float draw_3 = rng.randf();
				release_at(s.p + Vector3(draw_3 - 0.5f, draw_2 - 0.5f, draw_1 - 0.5f) * 0.05f, s.kind, 1);
			}
			expect -= 1.0f;
		}
	}
}

void SeedDown3D::release_at(const Vector3 &p_position, int p_kind, int p_count) {
	if (max_seeds <= 0) {
		return;
	}
	for (int i = 0; i < p_count; i++) {
		Seed &s = seeds[next_slot];
		next_slot = (next_slot + 1) % max_seeds;
		s = Seed();
		s.p = p_position;
		s.kind = uint8_t(CLAMP(p_kind, 0, KIND_MAX - 1));
		s.scale = 0.85f + 0.3f * rng.randf();
		s.spin = rng.randf() * Math::TAU;
		s.alive = true;
		released++;
	}
}

// The world's answers for one chunk of the seeds. On worker threads.
void SeedDown3D::_step_ahead(uint32_t p_chunk, const WorldWeather *p_weather) {
	const uint32_t end = MIN((p_chunk + 1) * STEP_AHEAD_CHUNK, seeds.size());
	for (uint32_t i = p_chunk * STEP_AHEAD_CHUNK; i < end; i++) {
		const Seed &s = seeds[i];
		if (!s.alive || (s.lying >= 0.0f && s.on_water)) {
			continue;
		}
		StepAhead &a = step_ahead[i];
		if (s.lying >= 0.0f) {
			a.wind = p_weather->wind_at(s.p, 0.1f);
			continue;
		}
		a.ground = _ground_at(s.p);
		a.wind = p_weather->wind_at(s.p, MAX(float(s.p.y) - a.ground, 0.05f));
		a.wetness = p_weather->surface_wetness_at(s.p);
	}
}

// p_steps steps of every seed: the world read ahead once, each seed moved in turn, then the ones aloft landed.
void SeedDown3D::_step_seeds(float p_delta, int p_steps, const WorldWeather *p_weather) {
	flying.clear();
	uint32_t alive = 0;
	for (const Seed &s : seeds) {
		alive += s.alive ? 1 : 0;
	}
	if (alive == 0) {
		return;
	}
	step_ahead.resize(seeds.size());
	const uint32_t chunks = Math::division_round_up(uint32_t(seeds.size()), STEP_AHEAD_CHUNK);
	// A script's weather (a stub) answers on the main thread only, and so does the node's own height, which stands in
	// for the ground where there is no weather.
	if (p_weather->has_provider() && p_weather->get_script_instance() == nullptr && alive >= STEP_AHEAD_CHUNK) {
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		pool->wait_for_group_task_completion(pool->add_template_group_task(this, &SeedDown3D::_step_ahead, p_weather, chunks, -1, true, SNAME("SeedDown3D seeds")));
	} else {
		for (uint32_t c = 0; c < chunks; c++) {
			_step_ahead(c, p_weather);
		}
	}
	for (uint32_t i = 0; i < seeds.size(); i++) {
		Seed &s = seeds[i];
		if (!s.alive) {
			continue;
		}
		const bool aloft = s.lying < 0.0f;
		for (int k = 0; k < p_steps && s.alive && (s.lying < 0.0f) == aloft; k++) {
			_step_seed(s, p_delta, p_weather, step_ahead[i]);
		}
		if (aloft) {
			flying.push_back(i);
		}
	}
	if (flying.is_empty()) {
		return;
	}
	// Landing: on open water it floats; on land it is caught in the grass or lies on bare ground.
	const WorldWater *water = WorldContracts::water();
	const bool wet = water->has_provider();
	if (wet) {
		flying_at.resize(flying.size());
		flying_water.resize(flying.size());
		for (uint32_t k = 0; k < flying.size(); k++) {
			const Vector3 &p = seeds[flying[k]].p;
			flying_at[k] = Vector3(p.x, step_ahead[flying[k]].ground, p.z);
		}
		water->heights_at(flying_at.ptr(), int(flying_at.size()), flying_water.ptr());
	}
	for (uint32_t k = 0; k < flying.size(); k++) {
		Seed &s = seeds[flying[k]];
		const float ground = step_ahead[flying[k]].ground;
		const bool on_water = wet && Math::is_finite(flying_water[k]) && flying_water[k] > ground + 0.005f;
		const float top = on_water ? flying_water[k] : ground;
		if (s.p.y <= top) {
			s.p.y = top + (on_water ? 0.002f : 0.004f);
			s.lying = 0.0f;
			s.on_water = on_water;
			s.v = Vector3();
			s.w_turb = 0.0f;
		}
	}
}

// Aloft the seed moves with the wind at its height and falls at its falling speed; the closing pappus of a damp
// seed falls two to three times faster (Seale et al. 2022). Turbulence near the ground lifts and drops it: a
// vertical gust w' as an Ornstein-Uhlenbeck process (Langevin model of dispersal; Nathan et al. 2002, Nature 418)
// with sigma_w about 1.25 u* and u* about a tenth of the local wind (neutral surface layer), its Lagrangian time
// about 0.5 z / sigma_w (Wilson and Sawford 1996), so the gusts near the grass are short. No drift correction for
// the turbulence's change with height (Thomson 1987): a seed near the ground lingers a little too long.
void SeedDown3D::_step_seed(Seed &p_seed, float p_delta, const WorldWeather *p_weather, const StepAhead &p_ahead) {
	if (p_seed.lying >= 0.0f) {
		p_seed.lying += p_delta;
		if (p_seed.lying > lie_time) {
			p_seed.alive = false;
			return;
		}
		if (p_seed.on_water) {
			const Vector3 flow = WorldContracts::water()->flow_at(p_seed.p);
			p_seed.p += Vector3(flow.x, 0.0f, flow.z) * p_delta;
			return;
		}
		// Lifted out of the grass again by a gust past the lift speed.
		const Vector3 &w = p_ahead.wind;
		const float u = Vector2(w.x, w.z).length();
		if (u > lift_speed && rng.randf() < p_delta * (u - lift_speed) * 0.5f) {
			p_seed.lying = -1.0f;
			p_seed.w_turb = 0.3f * u;
		}
		return;
	}
	const float h = MAX(float(p_seed.p.y) - p_ahead.ground, 0.05f);
	const Vector3 &wind = p_ahead.wind;
	const float u = Vector2(wind.x, wind.z).length();
	const float wet = CLAMP(p_ahead.wetness, 0.0f, 1.0f);
	const float fall = _fall_speed(p_seed.kind) * (1.0f + 1.5f * wet);
	const float sigma = 0.125f * u;
	const float tl = CLAMP(0.5f * h / MAX(sigma, 0.05f), 0.05f, 2.0f); // Eddies grow with height: T_L about 0.5 z / sigma_w.
	p_seed.w_turb += -p_seed.w_turb * p_delta / tl + sigma * Math::sqrt(2.0f * p_delta / tl) * float(rng.randfn(0.0f, 1.0f));
	// Its inertia is small: it takes the air's speed within a few hundredths of a second.
	const Vector3 air(wind.x, wind.y + p_seed.w_turb - fall, wind.z);
	p_seed.v = p_seed.v.lerp(air, MIN(1.0f, p_delta / 0.04f));
	p_seed.p += p_seed.v * p_delta;
	p_seed.spin += p_delta * (0.5f + u * 0.3f);
}

void SeedDown3D::advance(float p_seconds, bool p_release) {
	const WorldWeather *wm = WorldContracts::weather();
	const Vector3 cam = _camera_position();
	if (p_release && sources.is_empty()) {
		_refresh_sources(cam);
	}
	const float dt = 1.0f / 60.0f;
	for (float t = 0.0f; t < p_seconds; t += dt) {
		if (p_release) {
			_release(cam, dt, wm);
		}
		_step_seeds(dt, 1, wm);
	}
}

void SeedDown3D::refresh_sources() {
	_refresh_sources(_camera_position());
}

int SeedDown3D::get_aloft_count() const {
	int n = 0;
	for (const Seed &s : seeds) {
		n += (s.alive && s.lying < 0.0f) ? 1 : 0;
	}
	return n;
}

int SeedDown3D::get_lying_count() const {
	int n = 0;
	for (const Seed &s : seeds) {
		n += (s.alive && s.lying >= 0.0f) ? 1 : 0;
	}
	return n;
}

Dictionary SeedDown3D::get_step_counts() const {
	Dictionary counts;
	counts["moves"] = moves;
	counts["physics_steps"] = physics_steps;
	counts["usec"] = step_usec;
	counts["aloft_moved"] = aloft_moved;
	counts["aloft"] = get_aloft_count();
	counts["lying"] = get_lying_count();
	return counts;
}

int SeedDown3D::get_floating_count() const {
	int n = 0;
	for (const Seed &s : seeds) {
		n += (s.alive && s.lying >= 0.0f && s.on_water) ? 1 : 0;
	}
	return n;
}

PackedVector4Array SeedDown3D::get_seed_states() const {
	PackedVector4Array out;
	for (const Seed &s : seeds) {
		if (s.alive) {
			out.push_back(Vector4(s.p.x, s.p.y, s.p.z, s.lying));
		}
	}
	return out;
}

void SeedDown3D::clear_seeds() {
	for (Seed &s : seeds) {
		s.alive = false;
	}
	released = 0;
}

void SeedDown3D::set_max_seeds(int p_v) {
	max_seeds = CLAMP(p_v, 0, 20000);
	seeds.resize(max_seeds);
	for (Seed &s : seeds) {
		s.alive = false;
	}
	next_slot = 0;
}

// One diaspore as geometry (metres): the achene, the beak (dandelion) and the pappus bristles as thin two-sided
// strips, so the path tracer sees the same seeds. Colours by vertex: brown seed, white silk.
Ref<Mesh> SeedDown3D::_make_mesh(int p_kind) const {
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedInt32Array idx;
	auto quad = [&](const Vector3 &a, const Vector3 &b, const Vector3 &side, const Color &c) {
		const int i0 = verts.size();
		const Vector3 n = (b - a).cross(side).normalized();
		for (const Vector3 &v : { a - side, a + side, b + side, b - side }) {
			verts.push_back(v);
			normals.push_back(n);
			colors.push_back(c);
		}
		idx.append_array(PackedInt32Array({ i0, i0 + 1, i0 + 2, i0, i0 + 2, i0 + 3 }));
	};
	const Color brown(0.32f, 0.24f, 0.15f);
	const Color silk(0.93f, 0.93f, 0.9f);
	float radius = 0.007f, beak = 0.009f, seed_len = 0.003f, rise = 0.12f;
	int bristles = 24;
	if (p_kind == KIND_THISTLE) {
		radius = 0.014f;
		beak = 0.0f;
		seed_len = 0.004f;
		rise = 0.35f;
		bristles = 32;
	} else if (p_kind == KIND_WILLOWHERB) {
		radius = 0.009f;
		beak = 0.0f;
		seed_len = 0.0015f;
		rise = 0.8f;
		bristles = 20;
	}
	// The achene (two crossed strips), then the beak, then the bristles from its tip.
	const Vector3 seed_top(0, seed_len, 0);
	quad(Vector3(), seed_top, Vector3(0.0005f, 0, 0), brown);
	quad(Vector3(), seed_top, Vector3(0, 0, 0.0005f), brown);
	const Vector3 hub = seed_top + Vector3(0, beak, 0);
	if (beak > 0.0f) {
		quad(seed_top, hub, Vector3(0.00012f, 0, 0), Color(0.75f, 0.72f, 0.62f));
	}
	for (int i = 0; i < bristles; i++) {
		const float a = (i + 0.5f) * Math::TAU / bristles;
		const Vector3 out(Math::cos(a), rise, Math::sin(a));
		const Vector3 tip = hub + out.normalized() * radius;
		const Vector3 side = Vector3(-Math::sin(a), 0, Math::cos(a)) * 0.00015f;
		quad(hub, tip, side, silk);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = idx;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	mat->set_roughness(0.75f);
	mat->set_feature(BaseMaterial3D::FEATURE_BACKLIGHT, true);
	mat->set_backlight(Color(0.55f, 0.55f, 0.52f)); // Thin silk glows against the sun.
	mesh->surface_set_material(0, mat);
	return mesh;
}

// What a seed covers seen from each tilt of its axis (Look::cover, m2), its hairs' overlaps counted once, and where its faces
// look: for the seeds too small to draw as they are.
SeedDown3D::Look SeedDown3D::_look_of(const Ref<Mesh> &p_mesh) {
	Look look;
	const Array arrays = p_mesh->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
	const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	const Vector3 center = p_mesh->get_aabb().get_center();
	for (const Vector3 &v : vertices) {
		look.size = MAX(look.size, 2.0f * float(v.distance_to(center)));
	}
	// The faces come in pairs, a hair or a side of the seed each.
	Vector3 color;
	float total = 0.0f;
	for (int i = 0; i + 5 < indices.size(); i += 6) {
		const Vector3 &a = vertices[indices[i]];
		const float area = (vertices[indices[i + 1]] - a).cross(vertices[indices[i + 2]] - a).length();
		const Color c = colors[indices[i]];
		look.faces.push_back({ normals[indices[i]], area });
		color += Vector3(c.r, c.g, c.b) * area;
		total += area;
	}
	color /= total;
	look.color = Color(color.x, color.y, color.z);
	constexpr int CELLS = 256;
	LocalVector<uint8_t> grid;
	grid.resize(CELLS * CELLS);
	const float cell = look.size / CELLS;
	for (int t = 0; t < TILTS; t++) {
		const float squash = (t + 0.5f) / TILTS; // Evenly over the sphere of views.
		const Vector3 view(Math::sqrt(1.0f - squash * squash), squash, 0.0f);
		const Vector3 right(0, 0, 1);
		const Vector3 up = view.cross(right);
		memset(grid.ptr(), 0, grid.size());
		for (int i = 0; i + 2 < indices.size(); i += 3) {
			Vector2 p[3];
			Vector2 low(1e9f, 1e9f);
			Vector2 high(-1e9f, -1e9f);
			for (int k = 0; k < 3; k++) {
				const Vector3 at = vertices[indices[i + k]] - center;
				p[k] = Vector2(at.dot(right), at.dot(up)) / cell + Vector2(CELLS, CELLS) * 0.5f;
				low = low.min(p[k]);
				high = high.max(p[k]);
			}
			const float around = (p[1] - p[0]).cross(p[2] - p[0]);
			if (Math::is_zero_approx(around)) {
				continue;
			}
			for (int y = MAX(int(low.y), 0); y <= MIN(int(high.y), CELLS - 1); y++) {
				for (int x = MAX(int(low.x), 0); x <= MIN(int(high.x), CELLS - 1); x++) {
					const Vector2 at(x + 0.5f, y + 0.5f);
					bool inside = true;
					for (int k = 0; k < 3 && inside; k++) {
						inside = (p[(k + 1) % 3] - p[k]).cross(at - p[k]) * around >= 0.0f;
					}
					grid[y * CELLS + x] |= uint8_t(inside);
				}
			}
		}
		int covered = 0;
		for (const uint8_t c : grid) {
			covered += c;
		}
		look.cover[t] = MAX(covered, 1) * cell * cell;
		look.mean_cover += look.cover[t] / TILTS;
	}
	return look;
}

// A square facing up, for the small seeds.
Ref<Mesh> SeedDown3D::_make_small_mesh(const Ref<Mesh> &p_mesh, const Color &p_color) {
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(-0.5, 0, -0.5), Vector3(0.5, 0, -0.5), Vector3(0.5, 0, 0.5), Vector3(-0.5, 0, 0.5) });
	arrays[Mesh::ARRAY_NORMAL] = PackedVector3Array({ Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0) });
	arrays[Mesh::ARRAY_COLOR] = PackedColorArray({ p_color, p_color, p_color, p_color });
	arrays[Mesh::ARRAY_INDEX] = PackedInt32Array({ 0, 1, 2, 0, 2, 3 }); // Clockwise from above: its front.
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->surface_set_material(0, p_mesh->surface_get_material(0));
	return mesh;
}

void SeedDown3D::_ensure_draws() {
	for (int d = 0; d < DRAWS; d++) {
		if (draws[d]) {
			continue;
		}
		const int kind = d % KIND_MAX;
		if (d < KIND_MAX) {
			meshes[d] = _make_mesh(d);
			looks[d] = _look_of(meshes[d]);
		} else {
			meshes[d] = _make_small_mesh(meshes[kind], looks[kind].color);
		}
		Ref<MultiMesh> mm;
		mm.instantiate();
		mm->set_transform_format(MultiMesh::TRANSFORM_3D);
		mm->set_mesh(meshes[d]);
		mm->set_visible_instance_count(0);
		MultiMeshInstance3D *mi = memnew(MultiMeshInstance3D);
		mi->set_multimesh(mm);
		mi->set_as_top_level(true);
		add_child(mi, false, INTERNAL_MODE_FRONT);
		mi->set_global_transform(Transform3D());
		draws[d] = mi;
		multimeshes[d] = mm;
	}
}

// A seed that looks under this many of the least widths across is drawn as a small one; it stays one up to a tenth more.
static constexpr float SMALL_SIZE = 2.0f;
// How many least widths a small seed is drawn wide, on average over its tilts.
static constexpr float SMALL_WIDTH = 1.5f;

// Its size now: old seeds lying long shrink away in their last seconds (taken by the grass).
float SeedDown3D::_drawn_scale(const Seed &p_seed) const {
	return p_seed.lying >= 0.0f ? p_seed.scale * CLAMP((lie_time - p_seed.lying) / 5.0f, 0.0f, 1.0f) : p_seed.scale;
}

// How seed p_index is drawn as a small one: false for one left out. Its hairs, 0.3 mm wide, fall between the pixels' centres
// and it comes and goes from frame to frame. So it is a square of about a pixel and a half that covers what the seed does,
// times as much as makes up for the seeds left out (as LeafFall3D's small leaves; Cook et al. 2007, "Stochastic Simplification
// of Aggregate Detail"), lit as one of its hairs, picked by how much of each the viewer sees.
bool SeedDown3D::_small_basis(uint32_t p_index, const Basis &p_lies, const Vector3 &p_eye, float p_least, Basis &r_basis) const {
	const Seed &s = seeds[p_index];
	const Look &look = looks[s.kind];
	const float scale = _drawn_scale(s);
	const float width = SMALL_WIDTH * p_least;
	const float share = MIN(look.mean_cover * scale * scale / (width * width), 1.0f);
	const uint32_t chance = hash_murmur3_one_32(p_index);
	if (share <= 0.0f || float(chance) >= share * float(UINT32_MAX)) {
		return false;
	}
	const Vector3 view = (s.p - p_eye).normalized();
	const Vector3 toward = p_lies.xform_inv(view);
	const float side = scale * Math::sqrt(look.cover[MIN(int(Math::abs(toward.y) * TILTS), TILTS - 1)] / share);
	float seen = 0.0f;
	for (const Face &f : look.faces) {
		seen += Math::abs(f.normal.dot(toward)) * f.area;
	}
	float left = hash_murmur3_one_32(chance) / float(UINT32_MAX) * seen;
	uint32_t face = 0;
	for (; face + 1 < look.faces.size(); face++) {
		left -= Math::abs(look.faces[face].normal.dot(toward)) * look.faces[face].area;
		if (left <= 0.0f) {
			break;
		}
	}
	Vector3 normal = p_lies.xform(look.faces[face].normal);
	if (normal.dot(view) > 0.0f) {
		normal = -normal;
	}
	// Square to the viewer on the screen, in the hair's plane but no deeper than it is wide.
	const Vector3 right = view.get_any_perpendicular();
	const Vector3 down = view.cross(right);
	const float steep = MIN(float(normal.dot(view)), -1e-3f);
	const float depth_x = -float(right.dot(normal)) / steep;
	const float depth_z = -float(down.dot(normal)) / steep;
	const float depth = MIN(1.0f / MAX(MAX(Math::abs(depth_x), Math::abs(depth_z)), 1e-6f), 1.0f);
	r_basis.set_column(0, (right + view * (depth_x * depth)) * side);
	r_basis.set_column(1, normal * side);
	r_basis.set_column(2, (down + view * (depth_z * depth)) * side);
	return true;
}

// Each seed keeps its place in its kind's buffer while it lives, so that it is drawn with its own transform of the frame
// before, and is drawn from its second upload there on.
void SeedDown3D::_upload() {
	_ensure_draws();
	const Camera3D *camera = is_inside_tree() ? get_viewport()->get_camera_3d() : nullptr;
	const Vector3 eye = camera ? camera->get_global_position() : Vector3();
	const Vector3 forward = camera ? -camera->get_global_basis().get_column(2).normalized() : Vector3();
	const float pixel = camera && camera->get_projection() != Camera3D::PROJECTION_ORTHOGONAL ? min_pixels * drawn_pixel_angle(get_viewport(), camera, 1.0f) : 0.0f;
	const auto least_width = [&](const Seed &p_seed) { return pixel * MAX(float((p_seed.p - eye).dot(forward)), 0.0f); };
	const auto draw_of = [](const Seed &p_seed, bool p_small) { return p_seed.kind + (p_small ? int(KIND_MAX) : 0); };
	LocalVector<int> gaps[DRAWS];
	for (int d = 0; d < DRAWS; d++) {
		LocalVector<int> &at = places[d];
		for (uint32_t i = 0; i < at.size(); i++) {
			const Seed *s = at[i] >= 0 && at[i] < int(seeds.size()) ? &seeds[at[i]] : nullptr;
			if (!s || !s->alive || ((draw_of(*s, s->small) != d || s->place != int(i)) && (draw_of(*s, !s->small) != d || s->left_place != int(i)))) {
				at[i] = -1;
			}
		}
		while (!at.is_empty() && at[at.size() - 1] < 0) {
			at.resize(at.size() - 1);
		}
		for (int i = int(at.size()) - 1; i >= 0; i--) {
			if (at[i] < 0) {
				gaps[d].push_back(i);
			}
		}
	}
	for (uint32_t i = 0; i < seeds.size(); i++) {
		Seed &s = seeds[i];
		if (!s.alive) {
			continue;
		}
		const float limit = SMALL_SIZE * (s.small ? 1.1f : 1.0f) * least_width(s);
		const bool small = looks[s.kind].size * _drawn_scale(s) < limit;
		if (s.place >= 0) {
			if (!s.placed) {
				s.placed = true;
				s.left_place = -1;
				continue;
			}
			if (small == s.small) {
				continue;
			}
			// It is drawn where it was once more, while its new place gets somewhere to have moved from.
			s.left_place = s.place;
			s.placed = false;
		}
		s.small = small;
		const int d = draw_of(s, small);
		if (gaps[d].is_empty()) {
			s.place = places[d].size();
			places[d].push_back(i);
		} else {
			s.place = gaps[d][gaps[d].size() - 1];
			gaps[d].resize(gaps[d].size() - 1);
			places[d][s.place] = i;
		}
	}
	for (int d = 0; d < DRAWS; d++) {
		const LocalVector<int> &at = places[d];
		const int count = at.size();
		if (count == 0 && multimeshes[d]->get_visible_instance_count() == 0) {
			continue;
		}
		if (count > multimeshes[d]->get_instance_count()) {
			// The new buffer takes last frame's seeds first, so the frame that grows it keeps its motion vectors.
			const int room = Math::next_power_of_2(uint32_t(MAX(count, 64)));
			multimeshes[d]->set_instance_count(room);
			upload_buffers[d].resize_initialized(room * 12);
			RenderingServer::get_singleton()->multimesh_set_buffer(multimeshes[d]->get_rid(), upload_buffers[d]);
		}
		float *o = upload_buffers[d].ptrw();
		for (int i = 0; i < count; i++, o += 12) {
			const Seed *s = at[i] >= 0 ? &seeds[at[i]] : nullptr;
			bool shown = s && (draw_of(*s, s->small) == d ? s->placed : s->left_place >= 0);
			Basis b;
			if (shown) {
				// Pappus up while aloft (the separated vortex ring keeps it so); tipped over lying in the grass.
				b = Basis(Vector3(0, 1, 0), s->spin);
				if (s->lying >= 0.0f && !s->on_water) {
					b = Basis(Vector3(Math::cos(s->spin), 0, Math::sin(s->spin)), 1.2f) * b;
				}
				if (d >= KIND_MAX) {
					shown = _small_basis(at[i], b, eye, MAX(least_width(*s), 1e-6f), b);
				} else {
					b.scale(Vector3(1, 1, 1) * MAX(_drawn_scale(*s), 1e-3f));
				}
			}
			if (s) {
				o[3] = s->p.x;
				o[7] = s->p.y;
				o[11] = s->p.z;
			}
			if (!shown) {
				// A gap, or a seed left out: too small to draw. Not zero, which a ray tracing instance cannot be.
				b = Basis::from_scale(Vector3(1, 1, 1) * LEFT_OUT_SCALE);
			}
			for (int row = 0; row < 3; row++) {
				for (int column = 0; column < 3; column++) {
					o[row * 4 + column] = b.rows[row][column];
				}
			}
		}
		if (count > 0) {
			RenderingServer::get_singleton()->multimesh_set_buffer(multimeshes[d]->get_rid(), upload_buffers[d]);
			AABB bounds;
			if (drawn_bounds(upload_buffers[d].ptr(), count, multimeshes[d]->get_mesh()->get_aabb(), bounds) && bounds != draws[d]->get_custom_aabb()) {
				draws[d]->set_custom_aabb(bounds);
			}
		}
		if (multimeshes[d]->get_visible_instance_count() != count) {
			multimeshes[d]->set_visible_instance_count(count);
		}
	}
}

void SeedDown3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				rng.seed(uint64_t(get_instance_id()));
				set_physics_process_internal(true);
				set_process_internal(true);
			}
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!enabled) {
				return;
			}
			if (still_shot) {
				upload_due = true;
				return;
			}
			// Once a frame, after its last physics step: the seeds move in steps as long as before, in the wind they
			// had at the first.
			const float step = float(get_physics_process_delta_time());
			steps_due++;
			physics_steps++;
			if (!Engine::get_singleton()->is_last_physics_step()) {
				break;
			}
			const int steps = steps_due;
			steps_due = 0;
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			const float dt = step * steps;
			const Vector3 cam = _camera_position();
			source_timer -= dt;
			if (source_timer <= 0.0f) {
				source_timer = 2.0f;
				_refresh_sources(cam);
			}
			const WorldWeather *wm = WorldContracts::weather();
			_release(cam, dt, wm);
			_step_seeds(step, steps, wm);
			aloft_moved += flying.size();
			const float r2 = (range * 1.5f) * (range * 1.5f);
			for (Seed &s : seeds) {
				if (s.alive && s.p.distance_squared_to(cam) > r2) {
					s.alive = false; // Gone out of view: its slot for another.
				}
			}
			step_usec += OS::get_singleton()->get_ticks_usec() - t0;
			moves++;
			upload_due = true;
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// The frame draws only where its last step left them.
			if (upload_due) {
				upload_due = false;
				_upload();
			}
		} break;
	}
}

void SeedDown3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &SeedDown3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &SeedDown3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_still_shot", "enabled"), &SeedDown3D::set_still_shot);
	ClassDB::bind_method(D_METHOD("is_still_shot"), &SeedDown3D::is_still_shot);
	ClassDB::bind_method(D_METHOD("set_max_seeds", "count"), &SeedDown3D::set_max_seeds);
	ClassDB::bind_method(D_METHOD("get_max_seeds"), &SeedDown3D::get_max_seeds);
	ClassDB::bind_method(D_METHOD("set_range", "metres"), &SeedDown3D::set_range);
	ClassDB::bind_method(D_METHOD("get_range"), &SeedDown3D::get_range);
	ClassDB::bind_method(D_METHOD("set_min_pixels", "pixels"), &SeedDown3D::set_min_pixels);
	ClassDB::bind_method(D_METHOD("get_min_pixels"), &SeedDown3D::get_min_pixels);
	ClassDB::bind_method(D_METHOD("set_release_rate", "per_second"), &SeedDown3D::set_release_rate);
	ClassDB::bind_method(D_METHOD("get_release_rate"), &SeedDown3D::get_release_rate);
	ClassDB::bind_method(D_METHOD("set_lie_time", "seconds"), &SeedDown3D::set_lie_time);
	ClassDB::bind_method(D_METHOD("get_lie_time"), &SeedDown3D::get_lie_time);
	ClassDB::bind_method(D_METHOD("set_lift_speed", "speed"), &SeedDown3D::set_lift_speed);
	ClassDB::bind_method(D_METHOD("get_lift_speed"), &SeedDown3D::get_lift_speed);
	ClassDB::bind_method(D_METHOD("release_at", "position", "kind", "count"), &SeedDown3D::release_at);
	ClassDB::bind_method(D_METHOD("advance", "seconds", "release"), &SeedDown3D::advance, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("refresh_sources"), &SeedDown3D::refresh_sources);
	ClassDB::bind_method(D_METHOD("get_source_count"), &SeedDown3D::get_source_count);
	ClassDB::bind_method(D_METHOD("get_released_count"), &SeedDown3D::get_released_count);
	ClassDB::bind_method(D_METHOD("get_step_counts"), &SeedDown3D::get_step_counts);
	ClassDB::bind_method(D_METHOD("get_aloft_count"), &SeedDown3D::get_aloft_count);
	ClassDB::bind_method(D_METHOD("get_lying_count"), &SeedDown3D::get_lying_count);
	ClassDB::bind_method(D_METHOD("get_floating_count"), &SeedDown3D::get_floating_count);
	ClassDB::bind_method(D_METHOD("get_seed_states"), &SeedDown3D::get_seed_states);
	ClassDB::bind_method(D_METHOD("clear_seeds"), &SeedDown3D::clear_seeds);
	ClassDB::bind_static_method("SeedDown3D", D_METHOD("get_fall_speed", "kind"), &SeedDown3D::get_fall_speed);
	ClassDB::bind_static_method("SeedDown3D", D_METHOD("get_kind_for_preset", "preset"), &SeedDown3D::get_kind_for_preset);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "still_shot"), "set_still_shot", "is_still_shot");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_seeds", PROPERTY_HINT_RANGE, "0,20000,1"), "set_max_seeds", "get_max_seeds");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "range", PROPERTY_HINT_RANGE, "1,500,0.5,suffix:m"), "set_range", "get_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_pixels", PROPERTY_HINT_RANGE, "0,4,0.05,suffix:px"), "set_min_pixels", "get_min_pixels");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "release_rate", PROPERTY_HINT_RANGE, "0,5,0.01,suffix:/s"), "set_release_rate", "get_release_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lie_time", PROPERTY_HINT_RANGE, "1,1000,1,suffix:s"), "set_lie_time", "get_lie_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lift_speed", PROPERTY_HINT_RANGE, "0.1,20,0.1,suffix:m/s"), "set_lift_speed", "get_lift_speed");

	BIND_ENUM_CONSTANT(KIND_DANDELION);
	BIND_ENUM_CONSTANT(KIND_THISTLE);
	BIND_ENUM_CONSTANT(KIND_WILLOWHERB);
	BIND_ENUM_CONSTANT(KIND_MAX);
}
