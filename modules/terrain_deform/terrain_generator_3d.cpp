/**************************************************************************/
/*  terrain_generator_3d.cpp                                              */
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

#include "terrain_generator_3d.h"
#include "terrain_height_import.h"
#include "terrain_river_3d.h"
#include "terrain_sculpt_layer_3d.h"

#include "world_cache.h"
#include "world_progress.h"

#include "core/os/thread.h"

#include "landscape_3d.h"
#include "terrain_brush_3d.h"
#include "terrain_coast.h"
#include "terrain_deformer_3d.h"
#include "terrain_dunes.h"
#include "terrain_erosion_filter.h"
#include "terrain_geology.h"
#include "terrain_glacial.h"
#include "terrain_guide_3d.h"
#include "terrain_hydraulic.h"
#include "terrain_runoff.h"
#include "terrain_sky.h"
#include "terrain_stream_power.h"
#include "modules/world/world_contracts.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/hashfuncs.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/path_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/curve.h"
#include "scene/resources/environment.h"
#include "scene/resources/material.h"
#include "scene/resources/sky.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <cmath>
#include <limits>

static inline int _gen_floor_div(int p_a, int p_b) {
	const int q = p_a / p_b;
	return (p_a % p_b != 0 && ((p_a < 0) != (p_b < 0))) ? q - 1 : q;
}

// Seeded hash in [0, 1): a cell's starting roughness, the only thing the seed changes. Small differences here pick
// different drainage networks, which is what makes two seeds different landscapes.
static inline double _gen_hash01(uint32_t p_seed, uint32_t p_i) {
	uint32_t x = p_i * 0x9E3779B1u ^ (p_seed + 0x7F4A7C15u) * 0x85EBCA6Bu;
	x ^= x >> 16;
	x *= 0x7FEB352Du;
	x ^= x >> 15;
	x *= 0x846CA68Bu;
	x ^= x >> 16;
	return double(x) / 4294967296.0;
}

// Smooth value noise in -1..1 (bilinear with a smoothstep fade on a hashed lattice), for slow wobbles.
static double _gen_value_noise(uint32_t p_seed, double p_x, double p_z, double p_wavelength) {
	const double x = p_x / p_wavelength, z = p_z / p_wavelength;
	const double fx = Math::floor(x), fz = Math::floor(z);
	const int32_t ix = int32_t(fx), iz = int32_t(fz);
	double tx = x - fx, tz = z - fz;
	tx = tx * tx * (3.0 - 2.0 * tx);
	tz = tz * tz * (3.0 - 2.0 * tz);
	auto at = [&](int32_t a, int32_t b) { return 2.0 * _gen_hash01(p_seed, uint32_t(a) * 73856093u ^ uint32_t(b) * 19349663u) - 1.0; };
	const double a = Math::lerp(at(ix, iz), at(ix + 1, iz), tx);
	const double b = Math::lerp(at(ix, iz + 1), at(ix + 1, iz + 1), tx);
	return Math::lerp(a, b, tz);
}

void TerrainGenerator3D::set_size(const Vector2 &p_size) {
	size = Vector2(MAX(p_size.x, real_t(0.0)), MAX(p_size.y, real_t(0.0)));
	update_configuration_warnings();
}

void TerrainGenerator3D::set_cell_size(real_t p_size) {
	cell_size = MAX(p_size, real_t(0.25));
	update_configuration_warnings();
}

Rect2 TerrainGenerator3D::get_world_rect() const {
	// Worker threads (rock and plant placement) read the centre the main thread kept: a node's global transform is
	// main-thread only.
	const Vector3 c = !is_inside_tree() ? get_position() : (Thread::is_main_thread() ? get_global_position() : world_centre);
	return Rect2(c.x - size.x * 0.5, c.z - size.y * 0.5, size.x, size.y);
}

Node *TerrainGenerator3D::_get_terrain_node() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	Node *node = get_node_or_null(terrain_path);
	if (node) {
		return node;
	}
	TerrainDeformer3D *def = Object::cast_to<TerrainDeformer3D>(get_node_or_null(deformer_path));
	if (def) {
		return def->get_node_or_null(def->get_terrain());
	}
	return nullptr;
}

void TerrainGenerator3D::_build_uplift(LocalVector<double> &r_uplift) const {
	const Rect2 rect = get_world_rect();
	const int n = nx * ny;
	LocalVector<float> field;
	field.resize(n);
	for (int i = 0; i < n; i++) {
		field[i] = base_uplift;
	}

	// Painted map over the whole rectangle (red channel, 0..1).
	if (uplift_map.is_valid()) {
		Ref<Image> img = uplift_map->get_image();
		if (img.is_valid() && !img->is_empty()) {
			img = img->duplicate();
			if (img->is_compressed()) {
				img->decompress();
			}
			img->convert(Image::FORMAT_RF);
			const int iw = img->get_width();
			const int ih = img->get_height();
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					// Bilinear, texel centres at (k + 0.5) / size.
					const real_t u = CLAMP((real_t(x) / MAX(nx - 1, 1)) * iw - 0.5, real_t(0.0), real_t(iw - 1));
					const real_t v = CLAMP((real_t(z) / MAX(ny - 1, 1)) * ih - 0.5, real_t(0.0), real_t(ih - 1));
					const int u0 = int(u);
					const int v0 = int(v);
					const int u1 = MIN(u0 + 1, iw - 1);
					const int v1 = MIN(v0 + 1, ih - 1);
					const real_t fu = u - u0;
					const real_t fv = v - v0;
					const real_t a = Math::lerp(img->get_pixel(u0, v0).r, img->get_pixel(u1, v0).r, float(fu));
					const real_t b = Math::lerp(img->get_pixel(u0, v1).r, img->get_pixel(u1, v1).r, float(fu));
					field[z * nx + x] = MAX(field[z * nx + x], float(CLAMP(Math::lerp(a, b, fv), real_t(0.0), real_t(1.0))));
				}
			}
		}
	}

	// Ranges along Path3D curves: a raised-cosine band around the curve, its half width from the path's "width"
	// metadata or range_width, its strength from "uplift" metadata or 1.
	for (int r = 0; r < ranges.size(); r++) {
		Path3D *path = Object::cast_to<Path3D>(get_node_or_null(ranges[r]));
		if (!path || path->get_curve().is_null()) {
			continue;
		}
		const PackedVector3Array pts = path->get_curve()->get_baked_points();
		if (pts.size() < 2) {
			continue;
		}
		const Transform3D xf = path->get_global_transform();
		const real_t w = path->has_meta("width") ? real_t(path->get_meta("width")) : range_width;
		const real_t strength = path->has_meta("uplift") ? real_t(path->get_meta("uplift")) : real_t(1.0);
		if (w <= 0.0 || path->has_meta("basin")) {
			continue;
		}
		for (int s = 0; s + 1 < pts.size(); s++) {
			const Vector3 a3 = xf.xform(pts[s]);
			const Vector3 b3 = xf.xform(pts[s + 1]);
			const Vector2 a(a3.x, a3.z);
			const Vector2 b(b3.x, b3.z);
			const Vector2 ab = b - a;
			const real_t len2 = ab.length_squared();
			const int x0 = MAX(0, int(Math::floor((MIN(a.x, b.x) - w - rect.position.x) / cell_size)));
			const int x1 = MIN(nx - 1, int(Math::ceil((MAX(a.x, b.x) + w - rect.position.x) / cell_size)));
			const int z0 = MAX(0, int(Math::floor((MIN(a.y, b.y) - w - rect.position.y) / cell_size)));
			const int z1 = MIN(ny - 1, int(Math::ceil((MAX(a.y, b.y) + w - rect.position.y) / cell_size)));
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					const Vector2 p(rect.position.x + x * cell_size, rect.position.y + z * cell_size);
					const real_t t = len2 > 0.0 ? CLAMP((p - a).dot(ab) / len2, real_t(0.0), real_t(1.0)) : real_t(0.0);
					const real_t d = p.distance_to(a + ab * t) / w;
					if (d < 1.0) {
						const float v = float(strength * (0.5 + 0.5 * TerrainDMath::cos(Math::PI * d)));
						field[z * nx + x] = MAX(field[z * nx + x], v);
					}
				}
			}
		}
	}

	// Basins: paths with "basin" metadata scale the uplift down to their "uplift" share along the curve (raised
	// cosine over the width), after the map and ranges: a high bowl among the peaks, a cirque floor, a pass.
	for (int r = 0; r < ranges.size(); r++) {
		Path3D *path = Object::cast_to<Path3D>(get_node_or_null(ranges[r]));
		if (!path || path->get_curve().is_null() || !path->has_meta("basin")) {
			continue;
		}
		const PackedVector3Array pts = path->get_curve()->get_baked_points();
		const Transform3D xf = path->get_global_transform();
		const real_t w = path->has_meta("width") ? real_t(path->get_meta("width")) : range_width;
		const real_t share = path->has_meta("uplift") ? real_t(path->get_meta("uplift")) : real_t(0.0);
		if (w <= 0.0 || pts.is_empty()) {
			continue;
		}
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				const Vector2 p(rect.position.x + x * cell_size, rect.position.y + z * cell_size);
				real_t dmin = 1e30;
				for (int k = 0; k < pts.size(); k++) {
					const Vector3 a3 = xf.xform(pts[k]);
					if (k + 1 < pts.size()) {
						const Vector3 b3 = xf.xform(pts[k + 1]);
						const Vector2 a(a3.x, a3.z), ab = Vector2(b3.x, b3.z) - a;
						const real_t len2 = ab.length_squared();
						const real_t t = len2 > 0.0 ? CLAMP((p - a).dot(ab) / len2, real_t(0.0), real_t(1.0)) : real_t(0.0);
						dmin = MIN(dmin, p.distance_to(a + ab * t));
					} else {
						dmin = MIN(dmin, p.distance_to(Vector2(a3.x, a3.z)));
					}
				}
				const real_t d = dmin / w;
				if (d < 1.0) {
					const real_t c = 0.5 + 0.5 * TerrainDMath::cos(Math::PI * d);
					field[z * nx + x] *= float(Math::lerp(real_t(1.0), share, c));
				}
			}
		}
	}

	// Sculpting guides (TerrainGuide3D under the generator): raise guides as ranges, then lower guides as basins (each
	// cell takes its nearest point of the line, so a curve's overlapping segments do not compound).
	LocalVector<TerrainGuide3D *> guides;
	_guides(guides);
	LocalVector<float> near;
	for (int pass = 0; pass < 2; pass++) {
		for (TerrainGuide3D *g : guides) {
			if (!g->is_enabled() || int(g->get_mode()) != (pass == 0 ? TerrainGuide3D::MODE_RAISE : TerrainGuide3D::MODE_LOWER)) {
				continue;
			}
			PackedVector3Array pts = g->get_global_points();
			if (pts.is_empty()) {
				continue;
			}
			if (pts.size() == 1) {
				pts.push_back(pts[0]);
			}
			const real_t w = g->get_width();
			const real_t strength = g->get_strength();
			near.resize(n);
			for (int i = 0; i < n; i++) {
				near[i] = 0.0f;
			}
			int bx0 = nx, bx1 = -1, bz0 = ny, bz1 = -1;
			for (int sgi = 0; sgi + 1 < pts.size(); sgi++) {
				const Vector2 a(pts[sgi].x, pts[sgi].z);
				const Vector2 b(pts[sgi + 1].x, pts[sgi + 1].z);
				const Vector2 ab = b - a;
				const real_t len2 = ab.length_squared();
				const int x0 = MAX(0, int(Math::floor((MIN(a.x, b.x) - w - rect.position.x) / cell_size)));
				const int x1 = MIN(nx - 1, int(Math::ceil((MAX(a.x, b.x) + w - rect.position.x) / cell_size)));
				const int z0 = MAX(0, int(Math::floor((MIN(a.y, b.y) - w - rect.position.y) / cell_size)));
				const int z1 = MIN(ny - 1, int(Math::ceil((MAX(a.y, b.y) + w - rect.position.y) / cell_size)));
				bx0 = MIN(bx0, x0);
				bx1 = MAX(bx1, x1);
				bz0 = MIN(bz0, z0);
				bz1 = MAX(bz1, z1);
				for (int z = z0; z <= z1; z++) {
					for (int x = x0; x <= x1; x++) {
						const Vector2 q(rect.position.x + x * cell_size, rect.position.y + z * cell_size);
						const real_t t = len2 > 0.0 ? CLAMP((q - a).dot(ab) / len2, real_t(0.0), real_t(1.0)) : real_t(0.0);
						const real_t d = q.distance_to(a + ab * t) / w;
						if (d < 1.0) {
							near[z * nx + x] = MAX(near[z * nx + x], float(0.5 + 0.5 * TerrainDMath::cos(Math::PI * d)));
						}
					}
				}
			}
			for (int z = bz0; z <= bz1; z++) {
				for (int x = bx0; x <= bx1; x++) {
					const float c = near[z * nx + x];
					if (c <= 0.0f) {
						continue;
					}
					if (pass == 0) {
						field[z * nx + x] = MAX(field[z * nx + x], float(strength) * c);
					} else {
						field[z * nx + x] *= Math::lerp(1.0f, float(strength), c);
					}
				}
			}
		}
	}

	// Noise modulates what the map and ranges set: 1 where the noise is high, 1 - strength where it is low.
	if (uplift_noise.is_valid() && uplift_noise_strength > 0.0) {
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				const real_t t = CLAMP(0.5 + 0.5 * uplift_noise->get_noise_2d(rect.position.x + x * cell_size, rect.position.y + z * cell_size), real_t(0.0), real_t(1.0));
				field[z * nx + x] *= float(1.0 - uplift_noise_strength * (1.0 - t));
			}
		}
	}

	r_uplift.resize(n);
	const double rate = double(uplift) * 1.0e-3; // mm/yr to m/yr
	for (int i = 0; i < n; i++) {
		r_uplift[i] = rate * double(field[i]);
	}
}

// The sky and sun windows near the camera (_sky_near_launch, _sun_near_update) read the ground on worker threads:
// every stage that replaces what _ground() reads waits for them first. The sky job's result is dropped (its tiles
// are launched again once the ground is final); the sun's is taken as it finished.
void TerrainGenerator3D::_wait_ground_readers() {
	_sun_near_finish(true);
	if (sky_near_group >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(sky_near_group);
		sky_near_group = -1;
		memdelete_notnull(sky_near_job);
		sky_near_job = nullptr;
	}
}

bool TerrainGenerator3D::generate() {
	// Readers on other threads (Landscape3D streaming heights) finish before any grid is replaced.
	_wait_ground_readers();
	touching_up = false;
	last_touch_rect = Rect2(); // a new world: everything changed
	touch_pending = Rect2();
	touch_all = false;
	_result_changed();
	emit_signal(SNAME("changing"));
	holes.clear(); // After those who read them on workers have stopped.
	if (size.x <= 0.0 || size.y <= 0.0) {
		clear_result();
		return false;
	}
	// An imported relief (base_height_map), read before anything is replaced: a map that does not load leaves the
	// last result as it was.
	TerrainHeightImport::Grid imported_grid;
	last_base_height_error = String();
	const bool imported = !base_height_map.is_empty() && nest_parent.is_empty();
	if (imported) {
		String err;
		if (!TerrainHeightImport::load(base_height_map, imported_grid, err)) {
			last_base_height_error = err;
			ERR_FAIL_V_MSG(false, vformat("TerrainGenerator3D: base_height_map \"%s\": %s.", base_height_map, err));
		}
	}
	import_pixel = imported ? MAX(size.x / MAX(imported_grid.width - 1, 1), size.y / MAX(imported_grid.height - 1, 1)) : 0.0;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// A parent's nests read this world: they leave it now and come back when they are made again on it.
	_nest_detach_all();
	// A nest (nest_parent): one-way nesting in a coarse run that already has its result (docs/ideas/steep-ranges.md,
	// "Fix 4: a nested fine run").
	TerrainGenerator3D *nest_up = _nest_parent_ready();
	if (nest_up) {
		nest_up->_nest_notify(true); // the parent's readers stop before this nest's grids change
	}
	if (TerrainGenerator3D *old = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(nest_parent_id))) {
		if (old != nest_up) {
			old->_nest_notify(true);
		}
		old->_nest_remove(this);
		if (old != nest_up) {
			old->_nest_rebake();
			old->_nest_notify(false);
		}
	}
	nest_parent_id = ObjectID();
	if (!nest_parent.is_empty() && !nest_up) {
		ERR_PRINT("TerrainGenerator3D: nest_parent has no result to nest in (generate it first); generating as a world of its own.");
	}
	nest_inflows.clear();
	_clear_layers();
	WorldProgress progress("generate", RTR("Generating terrain"), 100); // erosion, the longest stage, from 5 to 55
	int erosion_done = 0;
	int erosion_total = 0; // set once the levels are known
	auto erosion_step = [&]() { return 5 + 50 * MIN(erosion_done++, MAX(erosion_total, 1)) / MAX(erosion_total, 1); };
	progress.step(RTR("Preparing"), 0);
	if (nest_up) {
		// The nest's water leaves over every edge (into the parent's ground) and its levels are the parent's.
		outlet_edges = 15;
		ocean_edges = 0;
		sea_level = nest_up->sea_level;
		height_offset = nest_up->height_offset;
	}
	result_rect = get_world_rect();
	result_cell = cell_size;
	nx = int(Math::ceil(size.x / cell_size)) + 1;
	ny = int(Math::ceil(size.y / cell_size)) + 1;
	const int n = nx * ny;
	ERR_FAIL_COND_V_MSG(int64_t(nx) * ny > 64 * 1024 * 1024, false, "TerrainGenerator3D: grid too large; raise cell_size.");

	LocalVector<double> h, up, area, sed, rd, scratch, temp;
	LocalVector<int32_t> rec, stack, donor_count, donor_offset, donors, work, order;
	LocalVector<uint64_t> sort_keys;
	LocalVector<uint32_t> radix_count;
	LocalVector<uint8_t> flags;
	h.resize(n);
	area.resize(n);
	memset(area.ptr(), 0, sizeof(double) * n); // the layered rock reads the last step's area before the first
	sed.resize(n);
	rd.resize(n);
	scratch.resize(n);
	temp.resize(n);
	rec.resize(n);
	for (int i = 0; i < n; i++) {
		rec[i] = i;
	}
	stack.resize(n);
	donor_count.resize(n);
	donor_offset.resize(n + 1);
	donors.resize(n);
	work.resize(n);
	order.resize(n);
	sort_keys.resize(n * 2);
	radix_count.resize(65536);
	flags.resize(n);
	_build_uplift(up);
	// A nest: the parent's eroded ground in the solver's units (before its relief scale) on a grid of this rect at
	// p_dx, which holds the nest's edges (and its levels' edges) and the relaxation band.
	const double nest_scale = nest_up ? MAX(nest_up->result_scale, 1e-9) : 1.0;
	auto nest_base_grid = [&](int p_nx, int p_ny, double p_dx, LocalVector<double> &r_out) {
		r_out.resize(p_nx * p_ny);
		for (int z = 0; z < p_ny; z++) {
			for (int x = 0; x < p_nx; x++) {
				const real_t wx = result_rect.position.x + x * p_dx, wz = result_rect.position.y + z * p_dx;
				r_out[z * p_nx + x] = double(sea_level) + (double(nest_up->_sample(nest_up->heights, wx, wz)) - double(nest_up->height_offset) - double(sea_level)) / nest_scale;
			}
		}
	};
	LocalVector<double> nest_base;
	const double nest_w = nest_up ? double(nest_blend > 0.0 ? nest_blend : nest_up->result_cell * 2.0) : 0.0;
	if (nest_up) {
		// Uplift as the parent had it (its guides and maps), the parent's rivers entering over the edges as inflows.
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				up[z * nx + x] = double(nest_up->_sample(nest_up->uplift_field, result_rect.position.x + x * cell_size, result_rect.position.y + z * cell_size)) * 1.0e-3;
			}
		}
		nest_base_grid(nx, ny, cell_size, nest_base);
		_nest_inflows(nest_up);
	}
	for (int i = 0; i < n; i++) {
		h[i] = (nest_up ? nest_base[i] : double(sea_level)) + double(initial_roughness) * _gen_hash01(uint32_t(seed), uint32_t(i));
		sed[i] = 0.0;
	}
	// The relaxation band of a nest (Davies and Turner 1977; the limited-area models' specified and relaxation zones,
	// as WRF's one specified row and four relaxation rows): after each step the ground within nest_w of an edge is drawn
	// toward the parent's, fully at the edge, falling off as the square of the distance in.
	auto nest_relax = [&](int p_nx, int p_ny, double p_dx, double *p_h, const double *p_base) {
		if (!nest_up || !p_base) {
			return;
		}
		const int band = int(Math::ceil(nest_w / p_dx));
		auto at = [&](int x, int z) {
			const int d = MIN(MIN(x, p_nx - 1 - x), MIN(z, p_ny - 1 - z));
			const double t = 1.0 - double(d) * p_dx / nest_w;
			if (t > 0.0) {
				const int i = z * p_nx + x;
				p_h[i] += t * t * (p_base[i] - p_h[i]);
			}
		};
		for (int z = 0; z < p_ny; z++) {
			if (MIN(z, p_ny - 1 - z) < band) {
				for (int x = 0; x < p_nx; x++) {
					at(x, z);
				}
			} else {
				for (int x = 0; x < MIN(band, p_nx); x++) {
					at(x, z);
				}
				for (int x = MAX(p_nx - band, band); x < p_nx; x++) {
					at(x, z);
				}
			}
		}
	};

	TerrainStreamPower sp;
	sp.p.nx = nx;
	sp.p.ny = ny;
	sp.p.dx = cell_size;
	sp.p.dt = time_step;
	sp.p.erodibility = erodibility;
	sp.p.area_exponent = area_exponent;
	sp.p.diffusion = hillslope_diffusion;
	sp.p.deposition = deposition;
	result_deposition = deposition > 0.0;
	sp.p.talus = critical_slope > 0.0 ? TerrainDMath::tan(Math::deg_to_rad(double(critical_slope))) : 0.0;
	sp.p.base_level = sea_level;
	sp.p.outlet_edges = outlet_edges;
	sp.p.flow_exponent = flow_exponent;
	sp.b.height = h.ptr();
	sp.b.uplift = up.ptr();
	sp.b.area = area.ptr();
	sp.b.sediment = sed.ptr();
	sp.b.receiver = rec.ptr();
	sp.b.receiver_dist = rd.ptr();
	sp.b.stack = stack.ptr();
	sp.b.donor_count = donor_count.ptr();
	sp.b.donor_offset = donor_offset.ptr();
	sp.b.donors = donors.ptr();
	sp.b.work = work.ptr();
	sp.b.scratch = scratch.ptr();
	sp.b.temp = temp.ptr();
	sp.b.flags = flags.ptr();
	sp.b.order = order.ptr();
	sp.b.sort_keys = sort_keys.ptr();
	sp.b.radix_count = radix_count.ptr();

	// The sea is base level: its cells are outlets, held at sea_level, so the land drains to the coast. With no sea
	// and no outlet edge, one corner cell is the outlet so water can still leave.
	LocalVector<uint8_t> sea_mask;
	if (nest_up) {
		sea_mask.resize(n);
		memset(sea_mask.ptr(), 0, n); // a nest has no sea of its own: its edges are its outlets
	} else {
		_build_sea_mask(sea_mask);
	}
	has_sea = false;
	for (int i = 0; i < n && !has_sea; i++) {
		has_sea = sea_mask[i] != 0;
	}
	LocalVector<uint8_t> outlet_mask;
	if (has_sea) {
		sp.b.outlet = sea_mask.ptr();
		for (int i = 0; i < n; i++) {
			if (sea_mask[i]) {
				h[i] = sea_level;
			}
		}
	} else if (outlet_edges == 0) {
		outlet_mask.resize(n);
		memset(outlet_mask.ptr(), 0, n);
		outlet_mask[0] = 1;
		sp.b.outlet = outlet_mask.ptr();
	}

	// Land beyond the map draining in at the inflow markers, on every grid the steps run on.
	const LocalVector<InflowPoint> inflow_points = _inflow_points();
	LocalVector<double> inflow_fine, sill_fine, level_fine, water_fine;
	if (!inflow_points.is_empty()) {
		_inflow_grid(inflow_points, nx, ny, cell_size, sp.b.outlet, inflow_fine, sill_fine, level_fine, &water_fine);
		sp.b.inflow_area = inflow_fine.ptr();
		sp.b.sill = sill_fine.is_empty() ? nullptr : sill_fine.ptr();
		sp.b.sill_level = level_fine.is_empty() ? nullptr : level_fine.ptr();
	}

	// Layered rock (Forte, Yanites and Whipple 2016; Haviv et al. 2010): bands of hard rock in a sequence that rises
	// with the uplift. A node's rock is the layer at its stratigraphic height: the ground height minus the uplift
	// since the start (the rock under it has risen that far), plus the dip along its direction and a slow wobble.
	// Hard rock erodes strata_hardness times slower and stands at strata_cliff_angle, so where a river cuts down
	// through a hard band it steps down over a cliff: a knickpoint, a waterfall where the band is thick enough.
	LocalVector<double> strata_k, strata_talus, strata_offset, strata_depth, strata_creep;
	// A nest's rock is the parent's: its layers as risen by the parent's run.
	double strata_time = nest_up ? nest_up->result_strata_time : 0.0;
	const double soft_talus = critical_slope > 0.0 ? TerrainDMath::tan(Math::deg_to_rad(double(critical_slope))) : 0.0;
	const double hard_talus = TerrainDMath::tan(Math::deg_to_rad(double(strata_cliff_angle)));
	auto strata_weight = [&](double q) -> double {
		const double period = double(strata_spacing);
		const double phase = Math::fposmod(q, period) / period;
		const double f = double(strata_hard_fraction);
		const double inside = phase < f ? MIN(phase, f - phase) : -MIN(phase - f, 1.0 - phase);
		const double edge = MIN(2.0, 0.1 * period) / period; // a soft contact a couple of metres thick
		const double t = CLAMP((inside + edge) / (2.0 * edge), 0.0, 1.0);
		return t * t * (3.0 - 2.0 * t);
	};
	auto strata_prepare = [&](int p_nx, int p_ny, double p_dx) {
		if (!strata_enabled) {
			return;
		}
		const int nn = p_nx * p_ny;
		strata_k.resize(nn);
		strata_talus.resize(nn);
		strata_offset.resize(nn);
		strata_depth.resize(nn);
		strata_creep.resize(nn);
		const double dip = TerrainDMath::tan(Math::deg_to_rad(double(strata_dip)));
		const double dir = Math::deg_to_rad(double(strata_dip_direction));
		const double ddx = TerrainDMath::sin(dir), ddz = -TerrainDMath::cos(dir);
		for (int z = 0; z < p_ny; z++) {
			for (int x = 0; x < p_nx; x++) {
				const double px = result_rect.position.x + x * p_dx;
				const double pz = result_rect.position.y + z * p_dx;
				strata_offset[z * p_nx + x] = dip * (px * ddx + pz * ddz) + double(strata_wobble) * TerrainErosionFilter::fbm(uint32_t(seed) * 2654435761u + 17u, px, pz, 700.0, 3);
			}
		}
		sp.b.erodibility_scale = strata_k.ptr();
		sp.b.talus_cell = strata_talus.ptr();
		sp.b.hard_depth = strata_depth.ptr();
		sp.b.diffusion_scale = strata_creep.ptr();
	};
	auto strata_update = [&](int p_n, const double *p_h, const double *p_up) {
		if (!strata_enabled) {
			return;
		}
		// Hard rock erodes slowly everywhere, but only channels stand as cliffs and stop creeping: the river's bed holds
		// the step, while hillslopes in hard rock still fail along joints at the soft rock's critical slope (cliffs on
		// every hard hillslope cell would leave pinnacles on the grid).
		const double ac = double(strata_channel_area);
		for (int i = 0; i < p_n; i++) {
			const double q = p_h[i] - p_up[i] * strata_time + strata_offset[i];
			const double a = sp.b.area[i];
			const double g = ac <= 0.0 ? 1.0 : CLAMP((a - 0.5 * ac) / ac, 0.0, 1.0);
			const double wr = strata_weight(q);
			const double w = wr * g * g * (3.0 - 2.0 * g);
			const double depth = Math::fposmod(q, double(strata_spacing));
			strata_depth[i] = w > 0.5 && depth < double(strata_hard_fraction) * double(strata_spacing) ? depth : 0.0;
			strata_k[i] = 1.0 + (1.0 / double(strata_hardness) - 1.0) * wr;
			strata_talus[i] = soft_talus + (hard_talus - soft_talus) * w;
			strata_creep[i] = 1.0 - w;
		}
		// The soft rock right under a hard lip is the lower part of its face, worn back by the plunge pool and kept
		// as steep as the hard rock above it stands (Scheingross and Lamb 2017).
		for (int i = 0; i < p_n; i++) {
			const int r = sp.b.receiver[i];
			if (r != i && r >= 0 && r < p_n && strata_depth[i] > 0.0) {
				strata_talus[r] = MAX(strata_talus[r], strata_talus[i]);
			}
		}
	};
	// Ice ages between the rivers' steps (Cordonnier et al. 2023 alternate glacial and fluvial periods): every
	// eighth step the glaciers of the ground as it stands erode for glacial_share of those steps' time.
	TerrainGlacial glac;
	glac.p.ela = get_glacial_ela_used();
	glac.p.erodibility *= double(glacial_erosion);
	glac.p.sliding = glacial_sliding;
	glac.p.converged = glacial_converged;
	// Glaciers whose catchment lies beyond the map come in with their rivers: each inflow brings its off-map area
	// times the mean net balance there as ice.
	glac.sources.clear();
	if (glacial_inflow_balance > 0.0) {
		for (const InflowPoint &ip : inflow_points) {
			TerrainGlacial::Source src;
			src.u = (ip.position.x - result_rect.position.x) / MAX(result_rect.size.x, real_t(1.0));
			src.v = (ip.position.y - result_rect.position.y) / MAX(result_rect.size.y, real_t(1.0));
			src.q = ip.area * double(glacial_inflow_balance);
			glac.sources.push_back(src);
		}
	}
	// The ice ages between the river steps can run on a coarser ice grid (glacial_coarse_cell): the steady-ice solve
	// is 96% of the stage, and a grid twice as coarse has a quarter of the nodes and takes four times longer pseudo
	// steps. The last glaciation, the one whose basins and walls are left, always runs on glac's 64 m grid.
	TerrainGlacial glac_mid = glac;
	TerrainGlacial *mid = &glac;
	if (glacial_coarse_cell > 0.0) {
		glac_mid.p.cell = double(glacial_coarse_cell);
		mid = &glac_mid;
	}
	// glacial_converged: the last glaciation, whose forms are left, solves its ice to convergence; the ice ages
	// before it keep the quick pseudo steps (a converged solve takes about a second a step, and there are hundreds).
	if (glacial_converged) {
		glac_mid.p.converged = false;
		mid = &glac_mid;
	}
	// A nest keeps the parent's ice ages (in the ground it starts from): ice flowing in over its edges is not modelled.
	const bool glacial = glacial_enabled && glacial_erosion > 0.0 && !nest_up;
	uint64_t glacial_usec = 0;
	int glacial_count = 0;
	// Rock quality under the ice: joint density varies over hundreds of metres, and glaciers quarry well-jointed rock
	// far faster (Duhnforth et al. 2010). exp(variation x two octaves of noise), mean about 1; soft patches dig
	// basins, sound rock stands as bars (Cook and Swift 2012). Built per grid size (coarse levels have their own).
	std::vector<double> rock_scale, rock_combined;
	int rock_scale_nx = 0;
	auto glacial_scale = [&](int p_nx, int p_ny, double p_dx) -> const double * {
		if (glacial_rock_variation <= 0.0) {
			return nullptr;
		}
		if (rock_scale_nx != p_nx || rock_scale.size() != size_t(p_nx) * p_ny) {
			rock_scale.resize(size_t(p_nx) * p_ny);
			rock_scale_nx = p_nx;
			const uint32_t rs = uint32_t(seed) * 0x9E3779B1u + 4242u;
			const double L = double(glacial_rock_scale);
			for (int z = 0; z < p_ny; z++) {
				for (int x = 0; x < p_nx; x++) {
					const double wx = result_rect.position.x + x * p_dx, wz = result_rect.position.y + z * p_dx;
					const double v = 0.75 * _gen_value_noise(rs, wx, wz, L) + 0.35 * _gen_value_noise(rs + 1u, wx, wz, 0.43 * L);
					rock_scale[size_t(z) * p_nx + x] = TerrainDMath::exp(double(glacial_rock_variation) * v);
				}
			}
		}
		// Hard beds of the strata quarry slower too (riegels where a trough crosses a hard bed).
		if (strata_enabled && strata_k.size() == uint32_t(p_nx * p_ny)) {
			rock_combined.resize(rock_scale.size());
			for (size_t i = 0; i < rock_scale.size(); i++) {
				rock_combined[i] = rock_scale[i] * strata_k[i];
			}
			return rock_combined.data();
		}
		return rock_scale.data();
	};
	auto strata_step = [&](int p_n, const double *p_h, const double *p_up) -> double {
		strata_update(p_n, p_h, p_up);
		const double c = sp.step();
		strata_time += double(time_step);
		if (glacial && glacial_share > 0.0 && ++glacial_count % 8 == 0) {
			const uint64_t tg = OS::get_singleton()->get_ticks_usec();
			mid->erode(sp.b.height, sp.p.nx, sp.p.ny, sp.p.dx, 8.0 * double(time_step) * double(glacial_share), sp.b.sediment, sp.b.outlet, sp.b.sill, sp.b.sill_level, glacial_scale(sp.p.nx, sp.p.ny, sp.p.dx));
			glacial_usec += OS::get_singleton()->get_ticks_usec() - tg;
		}
		return c;
	};

	// Coarse to fine (the V-cycle of Tzathas et al. 2024, with our time-stepping solver at every level): the
	// steps run on grids halved 2x2 at a time, where the large-scale relief and drainage form for a sixteenth of
	// the cost per halving, then each finer level starts from the bilinear upsample of the one below (plus the
	// initial roughness, so flats break the same way) and runs refine_steps to grow its own small valleys,
	// hillslopes and talus. Uplift is restricted by full weighting, outlets and the sea by injection.
	int levels = 0;
	if (nest_up) {
		// A nest refines the parent's grid down to its own as the V-cycle's finer levels over this rect only (fixed
		// refinement patches, Berger and Oliger 1984, at a ratio of 2 a level): from the parent's cell, halving.
		int l = 0;
		while (l < 8 && double(cell_size) * double(1 << (l + 1)) <= double(nest_up->result_cell) * 1.001 && (nx - 1) % (1 << (l + 1)) == 0 && (ny - 1) % (1 << (l + 1)) == 0) {
			l++;
		}
		levels = l;
	} else {
		int cx = nx, cz = ny;
		const int max_levels = coarse_levels < 0 ? 8 : coarse_levels;
		while (levels < max_levels && (cx - 1) % 2 == 0 && (cz - 1) % 2 == 0 && (cx - 1) / 2 + 1 >= (coarse_levels < 0 ? 129 : 9) && (cz - 1) / 2 + 1 >= (coarse_levels < 0 ? 129 : 9)) {
			cx = (cx - 1) / 2 + 1;
			cz = (cz - 1) / 2 + 1;
			levels++;
		}
	}
	erosion_total = levels == 0 ? (nest_up ? refine_steps : steps) : (nest_up ? 0 : steps) + levels * refine_steps;
	double change = 0.0;
	// An imported relief (base_height_map) takes the place of the uplift and stream power run; everything after it
	// (routing, rivers, geology, scree, meanders, detail, the data maps) reads it as it would an eroded one. Its routing
	// reads a filled copy (Priority-Flood, Barnes et al. 2014): receivers and areas cross its hollows, the ground keeps
	// them.
	LocalVector<double> route_copy;
	auto route_kept = [&](LocalVector<double> &p_h) {
		route_copy = p_h;
		sp.b.height = route_copy.ptr();
		sp.route();
		sp.b.height = p_h.ptr();
	};
	sp.b.base_height = nest_up ? nest_base.ptr() : nullptr;
	// The erosion run in the world cache (the longest stage): keyed by the stored properties and the grids the run
	// reads, it keeps the state before the fine level's last step, and that step is run again from it, so the stream
	// power solver's buffers come out as a full run leaves them. Not for nests (they read the parent's run).
	String run_key;
	Vector<uint8_t> run_hit;
	if (cache_stages && WorldCache::is_enabled() && levels > 0 && !nest_up && !imported && refine_steps > 0) {
		WorldCacheKey key("erosion_run");
		if (key.object(this)) {
			const int32_t dims[] = { nx, ny, levels, 1 };
			key.bytes(dims, sizeof(dims));
			key.array(up.ptr(), n);
			const uint8_t has_outlet = sp.b.outlet ? 1 : 0;
			key.value(has_outlet);
			if (sp.b.outlet) {
				key.array(sp.b.outlet, n);
			}
			key.value(uint32_t(inflow_points.size()));
			for (const InflowPoint &ip : inflow_points) {
				const double v[] = { ip.position.x, ip.position.y, ip.area, ip.sill, ip.level, ip.erosion, ip.slope, ip.side.x, ip.side.y };
				key.bytes(v, sizeof(v));
			}
			for (const LocalVector<double> *g : { &inflow_fine, &sill_fine, &level_fine }) {
				key.value(uint32_t(g->size()));
				key.array(g->ptr(), g->size());
			}
			run_key = key.finish();
			if (!WorldCache::load_any("erosion_run", run_key, run_hit)) {
				run_hit.clear();
			}
		}
	}
	// Layout: int32 n, glacial_count, warm size; doubles strata_time; then h, sed, area (doubles), receiver (int32),
	// the warm state (doubles).
	auto run_capture = [&]() {
		std::vector<double> warm;
		if (glacial) {
			mid->save_warm(warm);
		}
		Vector<uint8_t> blob;
		blob.resize(sizeof(int32_t) * 3 + sizeof(double) * (1 + 3 * size_t(n) + warm.size()) + sizeof(int32_t) * size_t(n));
		uint8_t *w = blob.ptrw();
		const int32_t head[] = { n, glacial_count, int32_t(warm.size()) };
		memcpy(w, head, sizeof(head));
		w += sizeof(head);
		memcpy(w, &strata_time, sizeof(double));
		w += sizeof(double);
		memcpy(w, h.ptr(), sizeof(double) * n);
		w += sizeof(double) * n;
		memcpy(w, sed.ptr(), sizeof(double) * n);
		w += sizeof(double) * n;
		memcpy(w, area.ptr(), sizeof(double) * n);
		w += sizeof(double) * n;
		memcpy(w, rec.ptr(), sizeof(int32_t) * n);
		w += sizeof(int32_t) * n;
		if (!warm.empty()) {
			memcpy(w, warm.data(), sizeof(double) * warm.size());
		}
		WorldCache::store("erosion_run", run_key, blob.ptr(), blob.size());
	};
	auto run_restore = [&]() -> bool {
		const size_t fixed = sizeof(int32_t) * 3 + sizeof(double) * (1 + 3 * size_t(n)) + sizeof(int32_t) * size_t(n);
		if (size_t(run_hit.size()) < fixed) {
			return false;
		}
		const uint8_t *r = run_hit.ptr();
		int32_t head[3];
		memcpy(head, r, sizeof(head));
		if (head[0] != n || head[2] < 0 || size_t(run_hit.size()) != fixed + sizeof(double) * size_t(head[2]) || (head[2] > 0) != glacial) {
			return false;
		}
		r += sizeof(head);
		if (head[2] > 0) {
			std::vector<double> warm(head[2]);
			memcpy(warm.data(), r + (fixed - sizeof(head)), sizeof(double) * warm.size());
			if (!mid->load_warm(warm.data(), warm.size())) {
				return false;
			}
		}
		glacial_count = head[1];
		memcpy(&strata_time, r, sizeof(double));
		r += sizeof(double);
		memcpy(h.ptr(), r, sizeof(double) * n);
		r += sizeof(double) * n;
		memcpy(sed.ptr(), r, sizeof(double) * n);
		r += sizeof(double) * n;
		memcpy(area.ptr(), r, sizeof(double) * n);
		r += sizeof(double) * n;
		memcpy(rec.ptr(), r, sizeof(int32_t) * n);
		return true;
	};
	if (imported) {
		// Row z of the map along +z, column x along +x, its corner pixels on the rectangle's corners (Landscape3D's
		// height_image and the tools' exports alike). The routing reads a filled copy (Priority-Flood, Barnes et al.
		// 2014): the map's own hollows are kept.
		const double lo = double(base_height_range.x), hi = double(base_height_range.y);
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				// By the node's place in the rectangle: the grid's last node can fall short of the far edge (size not a
				// multiple of the cell), and stretching the map over the nodes shifted it by up to a cell there.
				const double v = TerrainHeightImport::sample(imported_grid, double(x) * cell_size / MAX(double(size.x), 1e-6), double(z) * cell_size / MAX(double(size.y), 1e-6));
				const int i = z * nx + x;
				h[i] = lo + v * (hi - lo) - double(height_offset);
				sed[i] = 0.0;
			}
		}
		imported_grid.values.clear();
		levels = 0;
		strata_prepare(nx, ny, cell_size);
		route_kept(h);
		strata_update(n, h.ptr(), up.ptr());
	} else if (levels == 0) {
		strata_prepare(nx, ny, cell_size);
		// A nest that cannot refine level by level (its cell is not a power of two below the parent's, or its size not
		// a multiple): refine_steps on its own grid from the parent's ground.
		const int run_steps = nest_up ? refine_steps : steps;
		for (int s = 0; s < run_steps; s++) {
			progress.step(vformat(RTR("Erosion: step %d of %d"), s + 1, run_steps), erosion_step());
			change = strata_step(n, h.ptr(), up.ptr());
			nest_relax(nx, ny, cell_size, h.ptr(), nest_base.ptr());
		}
	} else {
		struct Level {
			int nx = 0, ny = 0;
			LocalVector<double> up, h, sed, inflow, sill, level, base;
			LocalVector<uint8_t> outlet;
		};
		LocalVector<Level> lv;
		lv.resize(levels + 1);
		lv[0].nx = nx;
		lv[0].ny = ny;
		for (int l = 1; l <= levels; l++) {
			const Level &f = lv[l - 1];
			Level &c = lv[l];
			c.nx = (f.nx - 1) / 2 + 1;
			c.ny = (f.ny - 1) / 2 + 1;
			const double *fu = l == 1 ? up.ptr() : f.up.ptr();
			const uint8_t *fo = l == 1 ? sp.b.outlet : (f.outlet.is_empty() ? nullptr : f.outlet.ptr());
			c.up.resize(c.nx * c.ny);
			if (fo) {
				c.outlet.resize(c.nx * c.ny);
			}
			for (int z = 0; z < c.ny; z++) {
				for (int x = 0; x < c.nx; x++) {
					double sum = 0.0, wsum = 0.0;
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							const int fx = 2 * x + dx, fz = 2 * z + dz;
							if (fx < 0 || fz < 0 || fx >= f.nx || fz >= f.ny) {
								continue;
							}
							const double w = (dx == 0 ? 2.0 : 1.0) * (dz == 0 ? 2.0 : 1.0);
							sum += w * fu[fz * f.nx + fx];
							wsum += w;
						}
					}
					c.up[z * c.nx + x] = sum / wsum;
					if (fo) {
						c.outlet[z * c.nx + x] = fo[(2 * z) * f.nx + 2 * x];
					}
				}
			}
			if (nest_up) {
				nest_base_grid(c.nx, c.ny, double(cell_size) * double(1 << l), c.base);
			}
		}
		const uint8_t *fine_outlet = sp.b.outlet;
		auto run = [&](int l, double *p_h, double *p_sed, int p_steps) {
			Level &L = lv[l];
			sp.p.nx = L.nx;
			sp.p.ny = L.ny;
			sp.p.dx = double(cell_size) * double(1 << l);
			sp.b.height = p_h;
			sp.b.sediment = p_sed;
			sp.b.uplift = l == 0 ? up.ptr() : L.up.ptr();
			sp.b.outlet = l == 0 ? fine_outlet : (L.outlet.is_empty() ? nullptr : L.outlet.ptr());
			const double *base = nest_up ? (l == 0 ? nest_base.ptr() : L.base.ptr()) : nullptr;
			sp.b.base_height = base;
			sp.invalidate_outlets();
			if (!inflow_points.is_empty()) {
				if (l == 0) {
					sp.b.inflow_area = inflow_fine.ptr();
					sp.b.sill = sill_fine.is_empty() ? nullptr : sill_fine.ptr();
					sp.b.sill_level = level_fine.is_empty() ? nullptr : level_fine.ptr();
				} else {
					_inflow_grid(inflow_points, L.nx, L.ny, sp.p.dx, sp.b.outlet, L.inflow, L.sill, L.level, nullptr);
					sp.b.inflow_area = L.inflow.ptr();
					sp.b.sill = L.sill.is_empty() ? nullptr : L.sill.ptr();
					sp.b.sill_level = L.level.is_empty() ? nullptr : L.level.ptr();
				}
			}
			strata_prepare(L.nx, L.ny, sp.p.dx);
			for (int s = 0; s < p_steps; s++) {
				if (l == 0 && s == p_steps - 1 && !run_key.is_empty() && run_hit.is_empty()) {
					run_capture();
				}
				progress.step(vformat(RTR("Erosion: level %d of %d, step %d of %d"), levels - l + 1, levels + 1, s + 1, p_steps), erosion_step());
				change = strata_step(L.nx * L.ny, p_h, sp.b.uplift);
				nest_relax(L.nx, L.ny, sp.p.dx, p_h, base);
			}
		};
		const bool restored = !run_hit.is_empty() && run_restore();
		print_verbose(vformat("TerrainGenerator3D: erosion run %s.", restored ? "from the world cache (its last step run again)" : (run_key.is_empty() ? "not cached" : (run_hit.is_empty() ? "computed and stored" : "cached piece not usable, computed"))));
		if (restored) {
			run(0, h.ptr(), sed.ptr(), 1); // the last step, from the state before it
		}
		// Coarsest level: the full run from the initial roughness.
		if (!restored) {
			Level &L = lv[levels];
			L.h.resize(L.nx * L.ny);
			L.sed.resize(L.nx * L.ny);
			for (int i = 0; i < L.nx * L.ny; i++) {
				const bool o = !L.outlet.is_empty() && L.outlet[i];
				L.h[i] = nest_up ? L.base[i] : (o ? double(sea_level) : double(sea_level) + double(initial_roughness) * _gen_hash01(uint32_t(seed), uint32_t(i)));
				L.sed[i] = 0.0;
			}
			if (!nest_up) {
				run(levels, L.h.ptr(), L.sed.ptr(), steps); // a nest's coarsest level is the parent's ground as it is
			}
		}
		for (int l = restored ? -1 : levels - 1; l >= 0; l--) {
			Level &c = lv[l + 1];
			Level &f = lv[l];
			double *fh = h.ptr();
			double *fs = sed.ptr();
			if (l > 0) {
				f.h.resize(f.nx * f.ny);
				f.sed.resize(f.nx * f.ny);
				fh = f.h.ptr();
				fs = f.sed.ptr();
			}
			const uint8_t *fo = l == 0 ? fine_outlet : (f.outlet.is_empty() ? nullptr : f.outlet.ptr());
			for (int z = 0; z < f.ny; z++) {
				const int z0 = MIN(z / 2, c.ny - 1), z1 = MIN(z0 + 1, c.ny - 1);
				const double tz = (z & 1) ? 0.5 : 0.0;
				for (int x = 0; x < f.nx; x++) {
					const int x0 = MIN(x / 2, c.nx - 1), x1 = MIN(x0 + 1, c.nx - 1);
					const double tx = (x & 1) ? 0.5 : 0.0;
					auto bil = [&](const LocalVector<double> &a) {
						const double a0 = a[z0 * c.nx + x0] * (1.0 - tx) + a[z0 * c.nx + x1] * tx;
						const double a1 = a[z1 * c.nx + x0] * (1.0 - tx) + a[z1 * c.nx + x1] * tx;
						return a0 * (1.0 - tz) + a1 * tz;
					};
					const int i = z * f.nx + x;
					if (fo && fo[i]) {
						fh[i] = double(sea_level);
					} else {
						fh[i] = bil(c.h) + double(initial_roughness) * _gen_hash01(uint32_t(seed) + 7919u * uint32_t(l + 1), uint32_t(i));
					}
					fs[i] = bil(c.sed);
				}
			}
			run(l, fh, fs, refine_steps);
			c.h.clear();
			c.sed.clear();
		}
		sp.p.nx = nx;
		sp.p.ny = ny;
		sp.p.dx = cell_size;
		sp.b.height = h.ptr();
		sp.b.sediment = sed.ptr();
		sp.b.uplift = up.ptr();
		sp.b.outlet = fine_outlet;
		sp.invalidate_outlets();
		sp.b.inflow_area = inflow_fine.is_empty() ? nullptr : inflow_fine.ptr();
		sp.b.sill = sill_fine.is_empty() ? nullptr : sill_fine.ptr();
		sp.b.sill_level = level_fine.is_empty() ? nullptr : level_fine.ptr();
		sp.b.base_height = nest_up ? nest_base.ptr() : nullptr;
	}
	// The last glaciation, after the rivers: its basins are left as they are (lakes, _basin_lakes), so the routing
	// below runs on a filled copy.
	glacial_ice.clear();
	last_glacial_eroded = 0.0;
	last_glacial_ice_area = 0.0;
	LocalVector<double> unfilled;
	// Scree: cliffs shed rock for scree_age years (postglacial rockwall retreat, about 0.5 mm/yr: Sass 2005;
	// Hales and Roering 2005); it falls down the steepest way, gathers in the gullies and stops at the cliff's foot,
	// where it builds cones against the wall at the angle of repose (talus cones, Statham 1976; Luckman 2013).
	// Loose and coarse: no soil is added on it.
	last_scree_volume = 0.0;
	scree_cover.clear();
	till_cover.clear();
	auto scree_pass = [&]() {
		progress.step(RTR("Scree"), 58);
		if (scree_age <= 0.0) {
			return;
		}
		const double c = double(cell_size);
		const double cliff = TerrainDMath::tan(Math::deg_to_rad(50.0)); // a rock wall, not a sharp crest between two slopes
		const double stream_area = 5.0e4; // m2: a perennial stream's head in these mountains
		const double foot = TerrainDMath::tan(Math::deg_to_rad(38.0));
		const double repose = TerrainDMath::tan(Math::deg_to_rad(double(talus_angle)));
		const double retreat = 0.0005;
		LocalVector<double> load, dep;
		load.resize(n);
		dep.resize(n);
		// Basins (the lakes to come): priority-flood fill from the map edge and the sea (Barnes, Lehman and Mulla
		// 2014). Rock falling into standing water sinks to its bed; cones are built only above the water line.
		LocalVector<double> water;
		water.resize(n);
		{
			typedef std::pair<double, int32_t> Item;
			std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
			LocalVector<uint8_t> seen;
			seen.resize(n);
			memset(seen.ptr(), 0, n);
			for (int i = 0; i < n; i++) {
				const int x = i % nx, z = i / nx;
				if (x == 0 || z == 0 || x == nx - 1 || z == ny - 1 || (sp.b.outlet && sp.b.outlet[i])) {
					water[i] = h[i];
					seen[i] = 1;
					pq.push(Item(h[i], i));
				}
			}
			while (!pq.empty()) {
				const Item it = pq.top();
				pq.pop();
				const int x = it.second % nx, z = it.second / nx;
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = x + dx, zz = z + dz;
						if ((dx == 0 && dz == 0) || xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
							continue;
						}
						const int j = zz * nx + xx;
						if (seen[j]) {
							continue;
						}
						seen[j] = 1;
						water[j] = MAX(h[j], it.first);
						pq.push(Item(water[j], j));
					}
				}
			}
		}
		// A river's floor: cells within 48 m of a channel draining 1 km2 or more. The river works its floor and
		// carries off the toe of any talus that reaches it, so no talus is laid there (its pools and lakes stay).
		{
			const int rr = MAX(1, int(Math::ceil(48.0 / c)));
			LocalVector<uint8_t> near;
			near.resize(n);
			memset(near.ptr(), 0, n);
			for (int i = 0; i < n; i++) {
				if (area[i] < 1.0e6) {
					continue;
				}
				const int x = i % nx, z = i / nx;
				for (int zz = MAX(z - rr, 0); zz <= MIN(z + rr, ny - 1); zz++) {
					for (int xx = MAX(x - rr, 0); xx <= MIN(x + rr, nx - 1); xx++) {
						near[zz * nx + xx] = 1;
					}
				}
			}
			for (int i = 0; i < n; i++) {
				if (near[i]) {
					water[i] = MAX(water[i], h[i] + 1.0);
				}
			}
		}
		auto wet = [&](int i) { return water[i] > h[i] + 0.5; };
		auto steepest = [&](int i, double &r_g) {
			const int x = i % nx, z = i / nx;
			int best = -1;
			r_g = 0.0;
			for (int dz = -1; dz <= 1; dz++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int xx = x + dx, zz = z + dz;
					if ((dx == 0 && dz == 0) || xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
						continue;
					}
					const int j = zz * nx + xx;
					const double g = (h[i] - h[j]) / ((dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * c);
					if (g > r_g) {
						r_g = g;
						best = j;
					}
				}
			}
			return best;
		};
		for (int i = 0; i < n; i++) {
			double g;
			steepest(i, g);
			load[i] = g > cliff ? retreat * scree_age * c * c * Math::sqrt(1.0 + g * g) : 0.0;
			dep[i] = 0.0;
		}
		LocalVector<int32_t> ord;
		ord.resize(n);
		for (int i = 0; i < n; i++) {
			ord[i] = i;
		}
		const double *hp = h.ptr();
		std::sort(ord.ptr(), ord.ptr() + n, [hp](int32_t a, int32_t b) { return hp[a] > hp[b] || (hp[a] == hp[b] && a < b); });
		const uint8_t *fixed = sp.b.outlet;
		for (int k = 0; k < n; k++) {
			const int32_t i = ord[k];
			if (load[i] <= 0.0) {
				continue;
			}
			double g;
			const int j = steepest(i, g);
			if (j < 0 || (fixed && fixed[j])) {
				continue; // into the sea or off the map
			}
			if (g < foot) {
				dep[i] += load[i]; // the foot of the wall
				continue;
			}
			// Down every lower neighbour by slope^4 (multiple flow directions, close to the steepest path): a plain
			// face spreads its fall into an apron along its foot, gullies gather theirs into cones.
			const int x = i % nx, z = i / nx;
			int nbs[8];
			double wts[8];
			int cnt = 0;
			double wsum = 0.0;
			for (int dz = -1; dz <= 1; dz++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int xx = x + dx, zz = z + dz;
					if ((dx == 0 && dz == 0) || xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
						continue;
					}
					const int q = zz * nx + xx;
					const double gq = (h[i] - h[q]) / ((dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * c);
					if (gq > 0.0) {
						nbs[cnt] = q;
						wts[cnt] = gq * gq * gq * gq;
						wsum += wts[cnt];
						cnt++;
					}
				}
			}
			for (int q = 0; q < cnt; q++) {
				const int t = nbs[q];
				if ((fixed && fixed[t]) || area[t] > stream_area || wet(t)) {
					continue; // a stream takes what falls into it (talus lines valleys, it does not dam them); a lake swallows it
				}
				load[t] += load[i] * wts[q] / wsum;
			}
		}
		// A half cone against the wall, V = pi r^2 t / 6 with t = r tan(repose), merged by maximum. Its toe is
		// concave (the larger blocks run further, fall sorting): the last third of the radius eases out.
		LocalVector<double> top;
		top.resize(n);
		memcpy(top.ptr(), h.ptr(), sizeof(double) * n);
		for (int i = 0; i < n; i++) {
			if (dep[i] <= 0.0) {
				continue;
			}
			last_scree_volume += dep[i];
			const double t = TerrainDMath::pow(6.0 * dep[i] * repose * repose / Math::PI, 1.0 / 3.0);
			const double r = t / repose;
			const int rc = int(Math::ceil(r / c)) + 1;
			const int x = i % nx, z = i / nx;
			for (int zz = MAX(z - rc, 0); zz <= MIN(z + rc, ny - 1); zz++) {
				for (int xx = MAX(x - rc, 0); xx <= MIN(x + rc, nx - 1); xx++) {
					const int j = zz * nx + xx;
					if ((fixed && fixed[j]) || area[j] > stream_area || wet(j)) {
						continue; // the stream keeps its bed (it carries off the toe), the lake its basin
					}
					const double d = Math::sqrt(double((xx - x) * (xx - x) + (zz - z) * (zz - z))) * c;
					const double u = d / r;
					double zc;
					if (u < 0.67) {
						zc = t - repose * d;
					} else {
						const double v = (u - 0.67) / 0.33; // 0..1 over the toe: slope eases to 0
						zc = t * 0.33 * (1.0 - v) * (1.0 - v);
						if (u >= 1.0) {
							zc = 0.0;
						}
					}
					top[j] = MAX(top[j], h[i] + zc);
				}
			}
		}
		// The cones from neighbouring foot cells merge by maximum and leave ribs between them; real aprons are
		// smooth sheets (the scree shifts, Statham 1976). Two 3x3 passes over the scree only, never below the rock.
		LocalVector<double> sm;
		sm.resize(n);
		for (int pass = 0; pass < 2; pass++) {
			memcpy(sm.ptr(), top.ptr(), sizeof(double) * n);
			for (int z = 1; z < ny - 1; z++) {
				for (int x = 1; x < nx - 1; x++) {
					const int i = z * nx + x;
					if (top[i] <= h[i] + 0.01) {
						continue;
					}
					double sum = 0.0;
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							sum += top[i + dz * nx + dx];
						}
					}
					sm[i] = MAX(h[i], sum / 9.0);
				}
			}
			memcpy(top.ptr(), sm.ptr(), sizeof(double) * n);
		}
		scree_cover.resize(n);
		for (int i = 0; i < n; i++) {
			scree_cover[i] = float(MAX(top[i] - h[i], 0.0)); // for the ground material: scree, not soil
			// An imported map already holds its talus cones (measured relief): the scree is only the ground's cover
			// there. Laid on again it stood up to 12 m proud of the map in lumps and steps on every wall.
			if (!imported) {
				h[i] = top[i];
			}
		}
	};
	// Meanders: on the flat alluvial floors the main rivers bend and migrate for meander_age years (Howard and Knutson
	// 1984: bank migration from the local curvature plus an upstream-weighted sum of it, Omega = -1, Gamma = 2.5;
	// Sylvester et al. 2019; Paris et al. 2023 for terrain), cut off their tightest loops (oxbows) and are carved
	// into the ground along their last course; the oxbows stay as shallow abandoned channels.
	last_meander_count = 0;
	last_oxbow_count = 0;
	LocalVector<uint8_t> meander_cell; // the cut channels: the fan backfill leaves them open
	auto meander_pass = [&]() {
		progress.step(RTR("Meanders"), 60);
		channels.clear();
		chan_buckets.clear();
		channel_of_cell.clear();
		if (meander_age <= 0.0) {
			return;
		}
		const double c = double(cell_size);
		// Drainage as the solver routes it (D8 on its priority-flood filled surface), so the reaches found here are
		// the courses the rivers take and the new channel replaces the old one exactly.
		LocalVector<int32_t> rcv, order;
		LocalVector<double> fill, acc;
		rcv.resize(n);
		order.resize(n);
		fill.resize(n);
		{
			LocalVector<double> keep;
			keep.resize(n);
			memcpy(keep.ptr(), h.ptr(), sizeof(double) * n);
			sp.route();
			memcpy(fill.ptr(), h.ptr(), sizeof(double) * n);
			memcpy(h.ptr(), keep.ptr(), sizeof(double) * n);
			for (int i = 0; i < n; i++) {
				rcv[i] = sp.b.receiver[i] == i ? -1 : sp.b.receiver[i];
				order[i] = sp.b.stack[i];
			}
		}
		// Drainage area on that tree, with the land beyond the map that drains in at the inflows.
		acc.resize(n);
		for (int i = 0; i < n; i++) {
			acc[i] = c * c + (water_fine.is_empty() ? 0.0 : water_fine[i]);
		}
		for (int k = int(order.size()) - 1; k >= 0; k--) {
			const int i = order[k];
			if (rcv[i] >= 0) {
				acc[rcv[i]] += acc[i];
			}
		}
		auto hb = [&](double px, double pz) { // bilinear ground at grid-metre coordinates
			const double fx = CLAMP(px / c, 0.0, double(nx - 1)), fz = CLAMP(pz / c, 0.0, double(ny - 1));
			const int x0 = MIN(int(fx), nx - 2), z0 = MIN(int(fz), ny - 2);
			const double tx = fx - x0, tz = fz - z0;
			return (h[z0 * nx + x0] * (1 - tx) + h[z0 * nx + x0 + 1] * tx) * (1 - tz) + (h[(z0 + 1) * nx + x0] * (1 - tx) + h[(z0 + 1) * nx + x0 + 1] * tx) * tz;
		};
		const double min_area = 2.0e6; // m2: rivers, not brooks
		LocalVector<uint8_t> used;
		used.resize(n);
		memset(used.ptr(), 0, n);
		LocalVector<int32_t> up_count;
		up_count.resize(n);
		memset(up_count.ptr(), 0, sizeof(int32_t) * n);
		for (int i = 0; i < n; i++) {
			if (rcv[i] >= 0 && acc[i] >= min_area && acc[rcv[i]] >= min_area) {
				up_count[rcv[i]]++;
			}
		}
		uint32_t rng = uint32_t(seed) * 0x9E3779B1u + 0x51ED27u;
		auto rnd = [&]() {
			rng ^= rng << 13;
			rng ^= rng >> 17;
			rng ^= rng << 5;
			return double(rng) / 4294967296.0;
		};
		struct Curve {
			LocalVector<Vector2> pts;
			double w = 10.0, z0 = 0.0, z1 = 0.0;
			LocalVector<LocalVector<Vector2>> oxbows;
			LocalVector<double> oxbow_t; // year each was cut off
			LocalVector<int32_t> cells;
		};
		LocalVector<Curve> curves;
		for (int head = 0; head < n; head++) {
			if (acc[head] < min_area || up_count[head] != 0 || used[head] || double(river_width_coefficient) * Math::sqrt(acc[head] * 6.0e-8) < 0.5 * c) {
				continue;
			}
			// Down the river; runs over the flat alluvial floor (gradient under Leopold and Wolman's (1957) meandering
			// threshold S = 0.012 Q^-0.44, loose fill over half a metre, not standing water) of at least 12 cells become
			// meander reaches. Gradient and fill are means over 9 cells along the river, so one D8 step does not cut a reach.
			LocalVector<int32_t> path;
			LocalVector<double> dist;
			for (int i = head; i >= 0 && !used[i]; i = rcv[i]) {
				used[i] = 1;
				if (sp.b.outlet && sp.b.outlet[i]) {
					break;
				}
				if (!path.is_empty()) {
					const int p0 = path[path.size() - 1];
					const int dx = i % nx - p0 % nx, dz = i / nx - p0 / nx;
					dist.push_back(dist[dist.size() - 1] + (dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * c);
				} else {
					dist.push_back(0.0);
				}
				path.push_back(i);
			}
			const int pn = int(path.size());
			LocalVector<uint8_t> flats;
			flats.resize(pn);
			for (int k = 0; k < pn; k++) {
				const int k0 = MAX(k - 4, 0), k1 = MIN(k + 4, pn - 1);
				double sm = 0.0;
				for (int t = k0; t <= k1; t++) {
					sm += sed[path[t]];
				}
				const int i = path[k];
				const double qm = MAX(acc[i] * 6.0e-8, 0.01);
				const double S = k1 > k0 ? (h[path[k0]] - h[path[k1]]) / (dist[k1] - dist[k0]) : 1.0;
				flats[k] = S < 0.012 * TerrainDMath::pow(qm, -0.44) && sm / (k1 - k0 + 1) > 0.1 && fill[i] - h[i] < 0.5 && h[i] > double(sea_level) + 1.5; // above the tidal reach
			}
			// A short steeper or thinner stretch (up to four cells) inside a floodplain does not end the reach.
			for (int k = 0, last = -1; k < pn; k++) {
				if (flats[k]) {
					if (last >= 0 && k - last - 1 <= 4) {
						for (int t = last + 1; t < k; t++) {
							flats[t] = 1;
						}
					}
					last = k;
				}
			}
			LocalVector<int32_t> run;
			for (int k = 0; k <= pn; k++) {
				const bool flat = k < pn && flats[k];
				if (flat) {
					run.push_back(path[k]);
				} else {
					if (run.size() >= 12) {
						Curve cv;
						cv.cells = run;
						const double a = acc[run[run.size() - 1]];
						cv.w = MAX(double(river_width_coefficient) * Math::sqrt(a * 6.0e-8), 4.0);
						for (uint32_t r = 0; r < run.size(); r++) {
							cv.pts.push_back(Vector2((run[r] % nx) * c, (run[r] / nx) * c));
						}
						curves.push_back(cv);
					}
					run.clear();
				}
			}
		}
		for (Curve &cv : curves) {
			const double w = cv.w;
			const double ds = MAX(0.25 * w, 2.0);
			auto resample = [&](LocalVector<Vector2> &p) {
				LocalVector<Vector2> o;
				o.push_back(p[0]);
				double carry = 0.0;
				for (uint32_t k = 1; k < p.size(); k++) {
					const Vector2 a = p[k - 1], b = p[k];
					const double L = a.distance_to(b);
					double t = ds - carry;
					while (t <= L) {
						o.push_back(a + (b - a) * real_t(t / L));
						t += ds;
					}
					carry = L - (t - ds);
				}
				if (o[o.size() - 1].distance_to(p[p.size() - 1]) > 0.25 * ds) {
					o.push_back(p[p.size() - 1]);
				} else {
					o[o.size() - 1] = p[p.size() - 1];
				}
				p = o;
			};
			// Smooth the D8 path, then resample at half a width.
			for (int pass = 0; pass < 4; pass++) {
				LocalVector<Vector2> q;
				q = cv.pts;
				for (uint32_t k = 1; k + 1 < cv.pts.size(); k++) {
					q[k] = (cv.pts[k - 1] + cv.pts[k] * 2.0f + cv.pts[k + 1]) * 0.25f;
				}
				cv.pts = q;
			}
			resample(cv.pts);
			cv.z0 = hb(cv.pts[0].x, cv.pts[0].y);
			cv.z1 = hb(cv.pts[cv.pts.size() - 1].x, cv.pts[cv.pts.size() - 1].y);
			const double floor_top = MAX(cv.z0, cv.z1) + 3.0; // banks above this are the valley's walls (bedrock)
			// A wander to start the bends: smooth noise along the river at about the meander wavelength (11 widths,
			// Leopold and Wolman 1960), a width high. Any start grows into the meander wavelength; this one gets there
			// sooner than a valley floor's straight run would.
			{
				double sacc = 0.0;
				LocalVector<Vector2> q;
				q = cv.pts;
				for (uint32_t k = 2; k + 2 < cv.pts.size(); k++) {
					sacc += cv.pts[k].distance_to(cv.pts[k - 1]);
					const Vector2 tg = (cv.pts[k + 1] - cv.pts[k - 1]).normalized();
					const double off = w * TerrainErosionFilter::fbm(uint32_t(seed) ^ 0x68E31DA4u, sacc, double(curves.size()) * 977.0, 11.0 * w, 2);
					q[k] += Vector2(-tg.y, tg.x) * real_t(off * MIN(1.0, MIN(double(k), double(cv.pts.size() - 1 - k)) / 6.0));
				}
				cv.pts = q;
				resample(cv.pts);
			}
			// m/yr of bank migration per unit dimensionless curvature: banks move about 2% of the width a year at R1 0.5,
			// the median of measured rates (Hooke 2003; Constantine et al. 2014). meanderpy's 0.3 w/yr is for big rivers in
			// fast-forward.
			const double kl = 0.04 * w;
			const double alpha = 2.0 * 0.02 / (w / 33.0); // 2 Cf / depth, meanderpy's Cf 0.02 and width/depth 33 (Sylvester et al. 2019)
			double t = 0.0;
			int guard = 0;
			while (t < meander_age && guard++ < 200000 && cv.pts.size() > 6) {
				const int m = int(cv.pts.size());
				LocalVector<double> r0, r1;
				LocalVector<Vector2> nrm;
				r0.resize(m);
				r1.resize(m);
				nrm.resize(m);
				for (int k = 0; k < m; k++) {
					const Vector2 a = cv.pts[MAX(k - 1, 0)], b = cv.pts[k], e = cv.pts[MIN(k + 1, m - 1)];
					const Vector2 tg = (e - a);
					const double L = MAX(double(tg.length()), 1e-6);
					nrm[k] = Vector2(-tg.y, tg.x) / real_t(L);
					// Signed curvature from the turning angle over the two segments.
					const Vector2 d1 = b - a, d2 = e - b;
					const double cr = double(d1.x) * d2.y - double(d1.y) * d2.x;
					const double l1 = MAX(double(d1.length()), 1e-6), l2 = MAX(double(d2.length()), 1e-6);
					const double ang = TerrainDMath::atan2(cr, double(d1.dot(d2)));
					r0[k] = (k == 0 || k == m - 1) ? 0.0 : ang / (0.5 * (l1 + l2)) * w;
					(void)l1;
				}
				// Curvature smoothed over a few points (two 1-2-1 passes), so the resampling's point-scale kinks do not
				// grow into loops of their own.
				for (int pass = 0; pass < 2; pass++) {
					LocalVector<double> sm;
					sm = r0;
					for (int k = 1; k + 1 < m; k++) {
						sm[k] = 0.25 * (r0[k - 1] + 2.0 * r0[k] + r0[k + 1]);
					}
					r0 = sm;
				}
				for (int k = 0; k < m; k++) {
					double sum = 0.0, wsum = 0.0, xi = 0.0;
					for (int q = k; q >= 0 && xi < 6.0 / alpha; q--) {
						const double g = TerrainDMath::exp(-alpha * xi);
						sum += r0[q] * g;
						wsum += g;
						if (q > 0) {
							xi += cv.pts[q].distance_to(cv.pts[q - 1]);
						}
					}
					r1[k] = -1.0 * r0[k] + 2.5 * (wsum > 0.0 ? sum / wsum : 0.0);
				}
				// The reach's ends hold (they meet the river's fixed course above and below): migration fades to nothing
				// over ten widths at each end, so the belt does not drift off and leave a straight run to a pinned end.
				LocalVector<double> hold;
				hold.resize(m);
				{
					double run = 0.0, len = 0.0;
					for (int k = 1; k < m; k++) {
						len += cv.pts[k].distance_to(cv.pts[k - 1]);
					}
					for (int k = 0; k < m; k++) {
						if (k > 0) {
							run += cv.pts[k].distance_to(cv.pts[k - 1]);
						}
						const double f = CLAMP(MIN(run, len - run) / (10.0 * w), 0.0, 1.0);
						hold[k] = f * f * (3.0 - 2.0 * f);
					}
				}
				for (int k = 0; k < m; k++) {
					r1[k] *= hold[k];
				}
				double vmax = 1e-9;
				for (int k = 2; k < m - 2; k++) {
					vmax = MAX(vmax, Math::abs(kl * r1[k]));
				}
				const double dt = MIN(meander_age - t, 0.25 * ds / vmax);
				for (int k = 2; k < m - 2; k++) {
					// Toward the outer bank: a bend turning left (positive curvature) moves right, against the left normal.
					// Banks of uneven strength (clay plugs, old fills: Motta et al. 2012) keep bending straight reaches.
					const double erod = 1.0 + 0.6 * TerrainErosionFilter::fbm(uint32_t(seed) ^ 0x2545F491u, cv.pts[k].x, cv.pts[k].y, 4.0 * w, 2);
					// ... and push it a little to one side or the other where they differ across the river, which seeds new
					// bends on a straight run (the upstream end feeds none: bends travel down the reach).
					// That pattern changes from flood to flood, faded between epochs of 300 years.
					const double ep = t / 300.0;
					const uint32_t e0 = uint32_t(ep);
					const double ef = ep - double(e0);
					const double n0 = TerrainErosionFilter::fbm((uint32_t(seed) ^ 0x1B873593u) + e0 * 0x9E3779B1u, cv.pts[k].x, cv.pts[k].y, 8.0 * w, 2);
					const double n1 = TerrainErosionFilter::fbm((uint32_t(seed) ^ 0x1B873593u) + (e0 + 1) * 0x9E3779B1u, cv.pts[k].x, cv.pts[k].y, 8.0 * w, 2);
					const double side = 0.3 * hold[k] * (n0 + (n1 - n0) * ef);
					const Vector2 np = cv.pts[k] - nrm[k] * real_t(kl * (erod * r1[k] + side) * dt);
					if (np.x < c || np.y < c || np.x > (nx - 2) * c || np.y > (ny - 2) * c) {
						continue;
					}
					if (hb(np.x, np.y) > floor_top) {
						continue; // the bank is the valley wall: rock, it does not move
					}
					cv.pts[k] = np;
				}
				t += dt;
				resample(cv.pts);
				// Cutoffs: a loop whose neck closes to under a width is cut through; the loop is left as an oxbow.
				// Chute cutoffs too (Howard 1996): within three widths, a course over five times the straight way across
				// is cut through the point bar in a flood.
				const uint32_t gap = uint32_t(MAX(8.0, Math::ceil(4.0 * w / ds))); // a loop is at least four widths round
				for (uint32_t a = 0; a < cv.pts.size() && (guard % 8) == 0; a++) {
					for (uint32_t b = a + gap; b < cv.pts.size(); b++) {
						const double dab = cv.pts[a].distance_to(cv.pts[b]);
						if (dab < MAX(0.9 * w, ds) || (dab < 3.0 * w && double(b - a) * ds > 5.0 * dab)) {
							LocalVector<Vector2> ox;
							for (uint32_t q = a; q <= b; q++) {
								ox.push_back(cv.pts[q]);
							}
							cv.oxbows.push_back(std::move(ox));
							cv.oxbow_t.push_back(t);
							LocalVector<Vector2> keep;
							for (uint32_t q = 0; q <= a; q++) {
								keep.push_back(cv.pts[q]);
							}
							for (uint32_t q = b; q < cv.pts.size(); q++) {
								keep.push_back(cv.pts[q]);
							}
							cv.pts = keep;
							// The new straight cut is not straight for long: the flood leaves it rough.
							for (uint32_t q = a > 2 ? a - 2 : 2; q < MIN(a + 3, cv.pts.size() - 2); q++) {
								const Vector2 tq = (cv.pts[q + 1] - cv.pts[q - 1]).normalized();
								cv.pts[q] += Vector2(-tq.y, tq.x) * real_t((rnd() - 0.5) * 0.3 * w);
							}
							b = cv.pts.size();
						}
					}
				}
			}
			// No bend tighter than 1.5 widths in radius (rivers' bends rarely are: Leopold and Wolman 1960, Hickin
			// 1974): the discrete model can kink tighter, and the water's ribbon would fold over itself there.
			for (int pass = 0; pass < 30; pass++) {
				bool kinked = false;
				LocalVector<Vector2> q;
				q = cv.pts;
				for (uint32_t k = 1; k + 1 < cv.pts.size(); k++) {
					const Vector2 d1 = cv.pts[k] - cv.pts[k - 1], d2 = cv.pts[k + 1] - cv.pts[k];
					const double ang = Math::abs(TerrainDMath::atan2(double(d1.x) * d2.y - double(d1.y) * d2.x, double(d1.dot(d2))));
					const double L = 0.5 * double(d1.length() + d2.length());
					if (ang > L / (1.5 * w)) {
						q[k] = (cv.pts[k - 1] + cv.pts[k + 1]) * 0.5f;
						kinked = true;
					}
				}
				cv.pts = q;
				if (!kinked) {
					break;
				}
				resample(cv.pts);
			}
			last_meander_count++;
		}
		// Carve: the floodplain is levelled back over the old straight course, then the channel is cut along the new
		// one (depth a twelfth of the width, at least a metre, parabolic across), its bed falling evenly from the
		// reach's top to its end; oxbows at half that depth.
		meander_cell.resize(n);
		memset(meander_cell.ptr(), 0, n);
		channel_of_cell.resize(n);
		for (int i = 0; i < n; i++) {
			channel_of_cell[i] = -1;
		}
		const Vector2 world0 = result_rect.position;
		for (Curve &cv : curves) {
			const double w = cv.w;
			const double depth = MAX(w / 12.0, 1.0);
			double total = 0.0;
			LocalVector<double> sacc;
			sacc.push_back(0.0);
			for (uint32_t k = 1; k < cv.pts.size(); k++) {
				total += cv.pts[k].distance_to(cv.pts[k - 1]);
				sacc.push_back(total);
			}
			// Fill the old course (and the cells beside it) to just over the floodplain's even fall, so the water takes
			// the new channel wherever the two cross.
			for (uint32_t k = 0; k < cv.cells.size(); k++) {
				const double plain = cv.z0 + (cv.z1 - cv.z0) * double(k) / double(MAX(int(cv.cells.size()) - 1, 1));
				const int cx = cv.cells[k] % nx, cz = cv.cells[k] / nx;
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = cx + dx, zz = cz + dz;
						if (xx < 0 || zz < 0 || xx >= nx || zz >= ny || (sp.b.outlet && sp.b.outlet[zz * nx + xx])) {
							continue;
						}
						double &hh = h[zz * nx + xx];
						const double up = MAX(plain + 0.3 - hh, 0.0);
						hh += up;
						sed[zz * nx + xx] += up;
					}
				}
			}
			// The cut eases in over three widths at the reach's head. At its foot the bed may not rise (the water would
			// pond behind the step): the river's course below is cut down to it instead (the tail, once the ground is final).
			auto ramp = [&](double p_s) { return CLAMP(p_s / (3.0 * w), 0.0, 1.0); };
			// The same channel at full resolution, for the ground and the rivers' points.
			auto add_channel = [&](const LocalVector<Vector2> &pts, const LocalVector<double> *sp_acc, double dep, double p_bed) {
				Channel ch;
				ch.reach = sp_acc != nullptr;
				ch.half_width = real_t(0.5 * w);
				ch.depth = real_t(dep);
				for (uint32_t k = 0; k < pts.size(); k++) {
					ch.points.push_back(world0 + pts[k]);
					const double plain = sp_acc ? cv.z0 + (cv.z1 - cv.z0) * (*sp_acc)[k] / MAX(total, 1.0) : p_bed + dep;
					const double d = sp_acc ? dep * ramp((*sp_acc)[k]) : dep;
					ch.bed.push_back(real_t(plain - d));
					ch.dep.push_back(real_t(d));
				}
				channels.push_back(std::move(ch));
				return int(channels.size()) - 1;
			};
			auto carve = [&](const LocalVector<Vector2> &pts, const LocalVector<double> *sp_acc, double dep, int p_channel) {
				const double half = 0.5 * w + 0.5 * c;
				for (uint32_t k = 0; k + 1 < pts.size(); k++) {
					const Vector2 a = pts[k], b = pts[k + 1];
					const int x0 = MAX(int((MIN(a.x, b.x) - half) / c), 0), x1 = MIN(int((MAX(a.x, b.x) + half) / c) + 1, nx - 1);
					const int z0 = MAX(int((MIN(a.y, b.y) - half) / c), 0), z1 = MIN(int((MAX(a.y, b.y) + half) / c) + 1, ny - 1);
					const Vector2 ab = b - a;
					const double l2 = MAX(double(ab.length_squared()), 1e-9);
					for (int z = z0; z <= z1; z++) {
						for (int x = x0; x <= x1; x++) {
							const Vector2 p(x * c, z * c);
							const double tt = CLAMP(double((p - a).dot(ab)) / l2, 0.0, 1.0);
							const double d = p.distance_to(a + ab * real_t(tt));
							if (d > half) {
								continue;
							}
							const double sfrac = sp_acc ? ((*sp_acc)[k] + tt * Math::sqrt(l2)) / MAX(total, 1.0) : 0.5;
							const double plain = cv.z0 + (cv.z1 - cv.z0) * sfrac;
							const double u = d / half;
							const double bed = plain - (sp_acc ? dep * ramp(sfrac * total) : dep) * (1.0 - u * u);
							const int i = z * nx + x;
							if (!(sp.b.outlet && sp.b.outlet[i])) {
								h[i] = MIN(h[i], bed);
								meander_cell[i] = 1;
								if (p_channel >= 0 && d <= 0.5 * w + 0.25 * c) {
									channel_of_cell[i] = p_channel;
								}
							}
						}
					}
				}
			};
			// Oxbows silt up after the cut (floods fill them from the river end; most are dry hollows within a few
			// centuries, Constantine et al. 2010): half the channel's depth when cut, an e-fold every 400 years, gone
			// under 0.15 m.
			for (uint32_t q = 0; q < cv.oxbows.size(); q++) {
				const LocalVector<Vector2> &ox = cv.oxbows[q];
				const double dep = 0.5 * depth * TerrainDMath::exp(-(meander_age - cv.oxbow_t[q]) / 400.0);
				if (dep < 0.15) {
					continue;
				}
				const double ends = 0.5 * (hb(ox[0].x, ox[0].y) + hb(ox[ox.size() - 1].x, ox[ox.size() - 1].y));
				add_channel(ox, nullptr, dep, ends - dep);
				carve(ox, nullptr, dep, -1);
				last_oxbow_count++;
			}
			{
				const int ci = add_channel(cv.pts, &sacc, depth, 0.0);
				channels[ci].foot_cell = cv.cells[cv.cells.size() - 1];
				carve(cv.pts, &sacc, depth, ci);
			}
		}
		_bucket_channels();
	};
	// Braided outwash: below the last glaciers the meltwater's gravel spreads over a wide flat floor and splits round
	// shifting bars (a sandur or valley train). Reaches above Leopold and Wolman's (1957) braiding threshold with ice in
	// their catchment get a braidplain about six widths across, graded flat across, and Murray and Paola's (1994)
	// cellular braided river runs over it for outwash_age years on a grid straightened along the reach: water shares
	// out to the three cells below by slope^0.5, carries gravel as (Q S)^2.5 and lets the banks fall in sideways.
	// The relief it leaves (channels and bars, scaled to the river's depth) is laid on the full-resolution ground; the
	// water takes the strongest thread.
	auto outwash_pass = [&]() {
		progress.step(RTR("Outwash"), 62);
		last_braid_count = 0;
		if (outwash_age <= 0.0 || glacial_ice.size() != uint32_t(n)) {
			return;
		}
		const double c = double(cell_size);
		const Vector2 world0 = result_rect.position;
		LocalVector<int32_t> rcv, order;
		LocalVector<double> fill, acc, ice;
		rcv.resize(n);
		order.resize(n);
		fill.resize(n);
		{
			LocalVector<double> keep;
			keep.resize(n);
			memcpy(keep.ptr(), h.ptr(), sizeof(double) * n);
			sp.route();
			memcpy(fill.ptr(), h.ptr(), sizeof(double) * n);
			memcpy(h.ptr(), keep.ptr(), sizeof(double) * n);
			for (int i = 0; i < n; i++) {
				rcv[i] = sp.b.receiver[i] == i ? -1 : sp.b.receiver[i];
				order[i] = sp.b.stack[i];
			}
		}
		acc.resize(n);
		ice.resize(n);
		for (int i = 0; i < n; i++) {
			acc[i] = c * c + (water_fine.is_empty() ? 0.0 : water_fine[i]);
			ice[i] = glacial_ice[i] > 2.0f ? acc[i] : 0.0; // a glacier coming in from beyond the map brings its meltwater too
		}
		for (int k = int(order.size()) - 1; k >= 0; k--) {
			const int i = order[k];
			if (rcv[i] >= 0) {
				acc[rcv[i]] += acc[i];
				// The braidplain dates from the ice's last stand, when the glacier fed it directly: lakes in the basins it
				// left behind came after.
				ice[rcv[i]] += ice[i];
			}
		}
		if (meander_cell.size() != uint32_t(n)) {
			meander_cell.resize(n);
			memset(meander_cell.ptr(), 0, n);
		}
		if (channel_of_cell.size() != uint32_t(n)) {
			channel_of_cell.resize(n);
			for (int i = 0; i < n; i++) {
				channel_of_cell[i] = -1;
			}
		}
		const double min_area = 2.0e6;
		LocalVector<uint8_t> used;
		used.resize(n);
		memset(used.ptr(), 0, n);
		LocalVector<int32_t> up_count;
		up_count.resize(n);
		memset(up_count.ptr(), 0, sizeof(int32_t) * n);
		for (int i = 0; i < n; i++) {
			if (rcv[i] >= 0 && acc[i] >= min_area && acc[rcv[i]] >= min_area) {
				up_count[rcv[i]]++;
			}
		}
		uint32_t rng = uint32_t(seed) * 0x2545F491u + 0x7F4A7C15u;
		auto rnd = [&]() {
			rng ^= rng << 13;
			rng ^= rng >> 17;
			rng ^= rng << 5;
			return double(rng) / 4294967296.0;
		};
		struct Reach {
			LocalVector<int32_t> cells;
			double w = 10.0;
		};
		LocalVector<Reach> reaches;
		for (int head = 0; head < n; head++) {
			if (acc[head] < min_area || up_count[head] != 0 || used[head]) {
				continue;
			}
			LocalVector<int32_t> path;
			LocalVector<double> dist;
			for (int i = head; i >= 0 && !used[i]; i = rcv[i]) {
				used[i] = 1;
				if (sp.b.outlet && sp.b.outlet[i]) {
					break;
				}
				if (!path.is_empty()) {
					const int p0 = path[path.size() - 1];
					const int dx = i % nx - p0 % nx, dz = i / nx - p0 / nx;
					dist.push_back(dist[dist.size() - 1] + (dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * c);
				} else {
					dist.push_back(0.0);
				}
				path.push_back(i);
			}
			const int pn = int(path.size());
			LocalVector<uint8_t> flags;
			flags.resize(pn);
			for (int k = 0; k < pn; k++) {
				const int k0 = MAX(k - 2, 0), k1 = MIN(k + 2, pn - 1);
				const int i = path[k];
				const double qm = MAX(acc[i] * 6.0e-8, 0.01);
				const double S = k1 > k0 ? (h[path[k0]] - h[path[k1]]) / (dist[k1] - dist[k0]) : 0.0;
				// Above the braiding line but not a torrent, fed by ice, out of the ice, dry, above the sea, not meandering.
				double sm = 0.0;
				for (int t = k0; t <= k1; t++) {
					sm += sed[path[t]];
				}
				// Gravel enough to braid: meltwater from ice upstream, or the thick fill of a fan (fans' streams braid,
				// Blair and McPherson 1994).
				const bool gravel = ice[i] >= 0.05 * acc[i] || sm / (k1 - k0 + 1) > 1.0;
				// Meltwater rivers braid at their summer floods, several times the mean flow: the threshold on that (bankfull)
				// discharge, taken as five times the mean for an ice-fed river.
				const double qb = ice[i] >= 0.05 * acc[i] ? 5.0 * qm : qm;
				flags[k] = acc[i] >= min_area && S >= 0.012 * TerrainDMath::pow(qb, -0.44) && S < 0.05 && gravel && glacial_ice[i] < 1.0f && fill[i] - h[i] < 0.5 && h[i] > double(sea_level) + 1.5 && !meander_cell[i];
			}
			for (int k = 0, last = -1; k < pn; k++) {
				if (flags[k]) {
					if (last >= 0 && k - last - 1 <= 5) {
						for (int t = last + 1; t < k; t++) {
							flags[t] = 1;
						}
					}
					last = k;
				}
			}
			LocalVector<int32_t> run;
			for (int k = 0; k <= pn; k++) {
				if (k < pn && flags[k] && !meander_cell[path[k]]) {
					run.push_back(path[k]);
				} else {
					if (run.size() >= 6) {
						Reach r;
						r.cells = run;
						r.w = MAX(double(river_width_coefficient) * Math::sqrt(acc[run[run.size() - 1]] * 6.0e-8), 4.0);
						reaches.push_back(r);
					}
					run.clear();
				}
			}
		}
		for (Reach &rc : reaches) {
			const double w = rc.w;
			const double half = CLAMP(6.0 * w, 3.0 * c, 400.0);
			const double ds = CLAMP(0.25 * w, 2.0, 8.0);
			const double depth = CLAMP(0.06 * w, 0.5, 2.0);
			// Centre line: the D8 path smoothed, resampled at ds; the floor's level along it smoothed and never rising.
			LocalVector<Vector2> cl;
			for (int32_t i : rc.cells) {
				cl.push_back(Vector2((i % nx) * c, (i / nx) * c));
			}
			for (int pass = 0; pass < 6; pass++) {
				LocalVector<Vector2> q;
				q = cl;
				for (uint32_t k = 1; k + 1 < cl.size(); k++) {
					q[k] = (cl[k - 1] + cl[k] * 2.0f + cl[k + 1]) * 0.25f;
				}
				cl = q;
			}
			LocalVector<double> lvl;
			const int cn = int(rc.cells.size());
			lvl.resize(cn);
			for (int k = 0; k < cn; k++) {
				double sm = 0.0;
				int cnt = 0;
				for (int t = MAX(k - 3, 0); t <= MIN(k + 3, cn - 1); t++) {
					sm += h[rc.cells[t]];
					cnt++;
				}
				lvl[k] = sm / cnt;
				if (k > 0) {
					lvl[k] = MIN(lvl[k], lvl[k - 1] - 1e-4 * c);
				}
			}
			LocalVector<Vector2> line;
			LocalVector<double> lz, sacc;
			line.push_back(cl[0]);
			lz.push_back(lvl[0]);
			sacc.push_back(0.0);
			{
				double carry = 0.0;
				for (int k = 1; k < cn; k++) {
					const Vector2 a = cl[k - 1], b = cl[k];
					const double L = a.distance_to(b);
					double t = ds - carry;
					while (t <= L) {
						line.push_back(a + (b - a) * real_t(t / L));
						lz.push_back(Math::lerp(lvl[k - 1], lvl[k], t / MAX(L, 1e-9)));
						sacc.push_back(sacc[sacc.size() - 1] + ds);
						t += ds;
					}
					carry = L - (t - ds);
				}
			}
			const int R = int(line.size());
			if (R < 8) {
				continue;
			}
			LocalVector<Vector2> nrm;
			nrm.resize(R);
			for (int k = 0; k < R; k++) {
				const Vector2 d = (line[MIN(k + 1, R - 1)] - line[MAX(k - 1, 0)]).normalized();
				nrm[k] = Vector2(-d.y, d.x);
			}
			const double S = MAX((lz[0] - lz[R - 1]) / MAX(sacc[R - 1], 1.0), 1e-3);
			// Grade the floor on the coarse grid: flat across, at the centre line's level, lowering only; the floor is
			// bare gravel (no soil, read as loose stones by the ground) and the fan backfill leaves it open.
			for (int k = 0; k + 1 < R; k++) {
				const Vector2 a = line[k], b = line[k + 1];
				const double hh = half + 0.5 * c;
				const int x0 = MAX(int((MIN(a.x, b.x) - hh) / c), 0), x1 = MIN(int((MAX(a.x, b.x) + hh) / c) + 1, nx - 1);
				const int z0 = MAX(int((MIN(a.y, b.y) - hh) / c), 0), z1 = MIN(int((MAX(a.y, b.y) + hh) / c) + 1, ny - 1);
				const Vector2 ab = b - a;
				const double l2 = MAX(double(ab.length_squared()), 1e-9);
				for (int z = z0; z <= z1; z++) {
					for (int x = x0; x <= x1; x++) {
						const Vector2 p(x * c, z * c);
						const double tt = CLAMP(double((p - a).dot(ab)) / l2, 0.0, 1.0);
						const double d = p.distance_to(a + ab * real_t(tt));
						if (d > hh) {
							continue;
						}
						const int i = z * nx + x;
						if (sp.b.outlet && sp.b.outlet[i]) {
							continue;
						}
						const double level = Math::lerp(lz[k], lz[k + 1], tt);
						// The floor's edge eases up into the valley side over the last cell.
						const double edge = CLAMP((d - half) / (0.5 * c), 0.0, 1.0);
						const double target = level + edge * MAX(h[i] - level, 0.0);
						if (h[i] > target) {
							sed[i] = MAX(sed[i] - (h[i] - target), 0.0);
							h[i] = target;
						}
						meander_cell[i] = 1;
						if (d <= half) {
							if (scree_cover.size() != uint32_t(n)) {
								scree_cover.resize(n);
								memset(scree_cover.ptr(), 0, sizeof(float) * n);
							}
							scree_cover[i] = 1.0f;
						}
					}
				}
			}
			// Murray and Paola's cellular braided river on the straightened floor: rows down the reach, columns across.
			const int C = MAX(int(2.0 * half / ds) + 1, 5);
			const double dn = 2.0 * half / double(C - 1);
			LocalVector<double> z, Q, Qn, qsin, qsout;
			z.resize(R * C);
			Q.resize(R * C);
			Qn.resize(R * C);
			qsin.resize(R * C);
			qsout.resize(R * C);
			for (int r = 0; r < R; r++) {
				for (int cc = 0; cc < C; cc++) {
					z[r * C + cc] = -S * r * ds + (rnd() - 0.5) * 0.02 * depth;
				}
			}
			const double dg = Math::sqrt(ds * ds + dn * dn);
			const double kl = 0.3; // bank collapse into a channel, per unit lateral slope (MP's lateral transport)
			const int iters = CLAMP(int(outwash_age / 5.0), 60, 900);
			for (int it = 0; it < iters; it++) {
				memset(Q.ptr(), 0, sizeof(double) * R * C);
				memset(qsin.ptr(), 0, sizeof(double) * R * C);
				memset(qsout.ptr(), 0, sizeof(double) * R * C);
				// The water comes in over the middle half of the top row, a little unevenly.
				for (int cc = C / 4; cc <= 3 * C / 4; cc++) {
					Q[cc] = 0.5 + rnd();
				}
				for (int r = 0; r < R; r++) {
					for (int cc = 0; cc < C; cc++) {
						const int i = r * C + cc;
						const double q = Q[i];
						if (q <= 0.0) {
							continue;
						}
						double s[3], wgt[3];
						int nb[3];
						double sum = 0.0;
						bool any_down = false;
						for (int t = 0; t < 3; t++) {
							const int k = cc + t - 1;
							nb[t] = (k >= 0 && k < C) ? k : -1;
							if (nb[t] < 0) {
								s[t] = 0.0;
								continue;
							}
							const double below = r + 1 < R ? z[(r + 1) * C + k] : z[r * C + k] - S * ds;
							s[t] = (z[i] - below) / (t == 1 ? ds : dg);
							any_down = any_down || s[t] > 0.0;
						}
						for (int t = 0; t < 3; t++) {
							wgt[t] = nb[t] < 0 ? 0.0 : (any_down ? (s[t] > 0.0 ? Math::sqrt(s[t]) : 0.0) : 1.0 / Math::sqrt(MAX(-s[t], 1e-6)));
							sum += wgt[t];
						}
						if (sum <= 0.0) {
							continue;
						}
						for (int t = 0; t < 3; t++) {
							if (wgt[t] <= 0.0) {
								continue;
							}
							const double qk = q * wgt[t] / sum;
							const double qs = TerrainDMath::pow(MAX(qk * s[t], 0.0), 2.5);
							qsout[i] += qs;
							if (r + 1 < R) {
								Q[(r + 1) * C + nb[t]] += qk;
								qsin[(r + 1) * C + nb[t]] += qs;
							}
						}
					}
				}
				// The top row is fed what it passes on (the river brings as much gravel as it can carry there).
				for (int cc = 0; cc < C; cc++) {
					qsin[cc] = qsout[cc];
				}
				double mx = 0.0;
				for (int i = 0; i < R * C; i++) {
					mx = MAX(mx, Math::abs(qsin[i] - qsout[i]));
				}
				if (mx <= 0.0) {
					break;
				}
				const double dt = 0.02 * S * ds / mx; // no cell moves more than a fiftieth of a row's drop a step
				for (int i = 0; i < R * C; i++) {
					z[i] += (qsin[i] - qsout[i]) * dt;
				}
				// Banks fall in sideways where the water runs below them.
				for (int r = 1; r < R; r++) {
					for (int cc = 0; cc + 1 < C; cc++) {
						const int a = r * C + cc, b = a + 1;
						const double f = kl * (z[a] - z[b]) / dn * (Q[a] + Q[b] > 0.0 ? 1.0 : 0.0) * 0.02 * S * ds;
						z[a] -= f;
						z[b] += f;
					}
				}
				memcpy(Qn.ptr(), Q.ptr(), sizeof(double) * R * C);
			}
			// The relief against the plane: each row's mean taken out, scaled so the deepest channels are the river's
			// depth, bars standing up to 0.4 of it; fading out over the floor's outer fifth.
			LocalVector<float> rel;
			rel.resize(R * C);
			LocalVector<double> devs;
			for (int r = 0; r < R; r++) {
				double m = 0.0;
				for (int cc = 0; cc < C; cc++) {
					m += z[r * C + cc];
				}
				m /= C;
				for (int cc = 0; cc < C; cc++) {
					rel[r * C + cc] = float(z[r * C + cc] - m);
					devs.push_back(z[r * C + cc] - m);
				}
			}
			devs.sort();
			const double low = -devs[uint32_t(0.03 * devs.size())];
			const double sc = low > 1e-9 ? depth / low : 0.0;
			for (int r = 0; r < R; r++) {
				const double ends = MIN(MIN(r * ds, (R - 1 - r) * ds) / (2.0 * w), 1.0); // eased in and out at the ends
				for (int cc = 0; cc < C; cc++) {
					const double u = Math::abs(-half + cc * dn) / half;
					const double fade = 1.0 - CLAMP((u - 0.8) / 0.2, 0.0, 1.0);
					rel[r * C + cc] = float(CLAMP(double(rel[r * C + cc]) * sc, -depth, 0.4 * depth) * fade * ends);
				}
			}
			// The mean-flow water surface: per row, the level that wets about 30% of the plain (Ashmore 1991: three to six
			// active threads across a braidplain), threads up to the river's depth under it, bars standing above it.
			LocalVector<float> stage_rel;
			stage_rel.resize(R);
			{
				LocalVector<float> rowv;
				rowv.resize(C);
				for (int r = 0; r < R; r++) {
					for (int cc = 0; cc < C; cc++) {
						rowv[cc] = rel[r * C + cc];
					}
					rowv.sort();
					stage_rel[r] = rowv[uint32_t(0.3 * (C - 1))];
				}
			}
			Channel bp;
			bp.stage_rel = stage_rel;
			bp.head_cell = rc.cells[MIN(2u, rc.cells.size() - 1)]; // a cell into the reach (the first may be a lake's)
			bp.half_width = real_t(0.5 * half); // the buckets reach twice this: the whole floor
			bp.braid_half = real_t(half);
			bp.braid_cols = C;
			bp.braid = rel;
			for (int k = 0; k < R; k++) {
				bp.points.push_back(world0 + line[k]);
				bp.bed.push_back(0.0f);
				bp.dep.push_back(0.0f);
			}
			channels.push_back(std::move(bp));
			// The water's thread: from the strongest inflow down the strongest flow of the last step.
			int col = C / 2;
			{
				double best = -1.0;
				for (int cc = 0; cc < C; cc++) {
					if (Qn[cc] > best) {
						best = Qn[cc];
						col = cc;
					}
				}
			}
			Channel th;
			th.reach = true;
			th.braid_thread = true;
			th.half_width = real_t(MAX(0.5 * w, 2.0));
			th.depth = real_t(0.5 * depth);
			for (int r = 0; r < R; r++) {
				if (r > 0) {
					int nb = col;
					double best = -1.0;
					for (int t = -1; t <= 1; t++) {
						const int k = col + t;
						if (k >= 0 && k < C && Qn[r * C + k] > best) {
							best = Qn[r * C + k];
							nb = k;
						}
					}
					col = nb;
				}
				const double off = -half + col * dn;
				th.points.push_back(world0 + line[r] + nrm[r] * real_t(off));
				th.bed.push_back(rel[r * C + col]); // relative to the floor until the ground is final
				th.dep.push_back(real_t(0.5 * depth));
			}
			for (int pass = 0; pass < 2; pass++) {
				LocalVector<Vector2> q;
				q = th.points;
				for (uint32_t k = 1; k + 1 < th.points.size(); k++) {
					q[k] = (th.points[k - 1] + th.points[k] * 2.0f + th.points[k + 1]) * 0.25f;
				}
				th.points = q;
			}
			th.points[0] = world0 + line[0];
			th.foot_cell = rc.cells[rc.cells.size() - 1];
			channels.push_back(std::move(th));
			const int ti = int(channels.size()) - 1;
			for (int32_t i : rc.cells) {
				channel_of_cell[i] = ti;
			}
			last_braid_count++;
		}
		_bucket_channels();
	};
	if (glacial && glacial_final > 0.0 && !imported) {
		progress.step(RTR("Last glaciation"), 56);
		const uint64_t tg = OS::get_singleton()->get_ticks_usec();
		glac.erode(h.ptr(), nx, ny, cell_size, double(glacial_final), sed.ptr(), sp.b.outlet, sill_fine.is_empty() ? nullptr : sill_fine.ptr(), level_fine.is_empty() ? nullptr : level_fine.ptr(), glacial_scale(nx, ny, cell_size));
		glacial_usec += OS::get_singleton()->get_ticks_usec() - tg;
		// Walls the ice left steeper than rock stands for long (the trough's side, the step below a riegel) shed
		// rockfall until they are no steeper than strata_cliff_angle; the debris piles at their feet. One
		// sweep from the highest cell down settles every pair, since each cell's higher neighbours are final first.
		{
			const double S = TerrainDMath::tan(Math::deg_to_rad(double(strata_cliff_angle)));
			LocalVector<int32_t> ord;
			ord.resize(n);
			for (int i = 0; i < n; i++) {
				ord[i] = i;
			}
			const double *hp = h.ptr();
			std::sort(ord.ptr(), ord.ptr() + n, [hp](int32_t a, int32_t b) { return hp[a] > hp[b] || (hp[a] == hp[b] && a < b); });
			const uint8_t *fixed = sp.b.outlet;
			for (int k = 0; k < n; k++) {
				const int32_t i = ord[k];
				if (fixed && fixed[i]) {
					continue;
				}
				const int x = i % nx, z = i / nx;
				double need = h[i];
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = x + dx, zz = z + dz;
						if ((dx == 0 && dz == 0) || xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
							continue;
						}
						const double d = (dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * double(cell_size);
						need = MAX(need, h[zz * nx + xx] - S * d);
					}
				}
				if (need > h[i]) {
					h[i] = need; // blocky rockfall debris, not alluvium: it keeps its detail
				}
			}
		}
		// Moraines: rock falling from the walls onto the ice rides it down to the margin and is dropped there; a
		// margin that stands still for moraine_age years builds a ridge (lateral along the sides, a terminal loop
		// at the snout) that can dam a lake (Benn and Evans 2010, ch. 11; Rowan, Egholm and Clark 2015).
		last_moraine_volume = 0.0;
		if (moraine_age > 0.0) {
			const double c = double(cell_size);
			const double wall = TerrainDMath::tan(Math::deg_to_rad(40.0));
			const double repose = TerrainDMath::tan(Math::deg_to_rad(34.0)); // fresh till's flanks
			const double retreat = 0.001; // m/yr of headwall retreat (Hallet, Hunter and Bogen 1996: 0.1 to several mm/yr)
			LocalVector<double> ice, s_top, debris, dep;
			LocalVector<uint8_t> carried;
			ice.resize(n);
			s_top.resize(n);
			debris.resize(n);
			dep.resize(n);
			carried.resize(n);
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					const int i = z * nx + x;
					ice[i] = glac.ice_at(x, z, cell_size);
					s_top[i] = h[i] + ice[i];
					debris[i] = 0.0;
					dep[i] = 0.0;
					carried[i] = 0;
				}
			}
			// The ice grid is 64 m: smooth its thickness on the fine grid (two box passes of 3 cells each way) so the
			// margin follows a curve, not the ice grid's steps; the glacier's edge is where it is 10 m thick (thinner
			// ice is the smooth solve's skirt over the slopes, not a glacier).
			{
				LocalVector<double> tmpb;
				tmpb.resize(n);
				for (int pass = 0; pass < 2; pass++) {
					for (int z = 0; z < ny; z++) {
						for (int x = 0; x < nx; x++) {
							double sum = 0.0;
							int w = 0;
							for (int d = -3; d <= 3; d++) {
								const int xx = CLAMP(x + d, 0, nx - 1);
								sum += ice[z * nx + xx];
								w++;
							}
							tmpb[z * nx + x] = sum / w;
						}
					}
					for (int z = 0; z < ny; z++) {
						for (int x = 0; x < nx; x++) {
							double sum = 0.0;
							int w = 0;
							for (int d = -3; d <= 3; d++) {
								const int zz = CLAMP(z + d, 0, ny - 1);
								sum += tmpb[zz * nx + x];
								w++;
							}
							ice[z * nx + x] = sum / w;
						}
					}
				}
				for (int i = 0; i < n; i++) {
					ice[i] = MAX(0.0, ice[i] - 9.0); // the glacier's edge at 10 m
					s_top[i] = h[i] + ice[i];
				}
			}
			auto slope_at = [&](int x, int z) {
				const int x0 = MAX(x - 1, 0), x1 = MIN(x + 1, nx - 1), z0 = MAX(z - 1, 0), z1 = MIN(z + 1, ny - 1);
				const double gx = (h[z * nx + x1] - h[z * nx + x0]) / ((x1 - x0) * c);
				const double gz = (h[z1 * nx + x] - h[z0 * nx + x]) / ((z1 - z0) * c);
				return Math::sqrt(gx * gx + gz * gz);
			};
			// Supply: bare walls steeper than 40 degrees retreat over the stand; their rock goes down the wall.
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					const int i = z * nx + x;
					if (ice[i] <= 1.0 && slope_at(x, z) > wall) {
						debris[i] = retreat * moraine_age * c * c * slope_at(x, z);
					}
				}
			}
			// Basal debris: what the ice quarried over the stand, its share of the last glaciation's wear. About half
			// leaves in the meltwater (outwash); the rest is carried to the margin as till (Hallet et al. 1996).
			{
				const std::vector<double> &worn = glac.get_total();
				if (worn.size() == size_t(n) && glacial_final > 0.0) {
					const double share = 0.5 * MIN(1.0, moraine_age / double(glacial_final));
					for (int i = 0; i < n; i++) {
						if (ice[i] > 1.0) {
							debris[i] += worn[i] * share * c * c;
						}
					}
				}
			}
			// Down the surface (bed + ice) from the top: on bare ground the rock only keeps going while the wall is
			// steep (otherwise it is talus, the rockfall above handles it); on the ice it rides to the first bare
			// cell, where it is dropped.
			LocalVector<int32_t> ord;
			ord.resize(n);
			for (int i = 0; i < n; i++) {
				ord[i] = i;
			}
			const double *sp_top = s_top.ptr();
			std::sort(ord.ptr(), ord.ptr() + n, [sp_top](int32_t a, int32_t b) { return sp_top[a] > sp_top[b] || (sp_top[a] == sp_top[b] && a < b); });
			for (int k = 0; k < n; k++) {
				const int32_t i = ord[k];
				if (debris[i] <= 0.0) {
					continue;
				}
				const bool on_ice = ice[i] > 1.0;
				if (!on_ice && carried[i]) {
					dep[i] += debris[i]; // the margin
					continue;
				}
				const int x = i % nx, z = i / nx;
				if (!on_ice && slope_at(x, z) <= wall) {
					continue; // talus below a wall that never reached the ice
				}
				// Multiple flow directions (Freeman 1991; Quinn et al. 1991): the load splits over every lower
				// neighbour by slope^1.1, so it spreads across the ice as flow lines diverge toward the margins
				// instead of gathering on one line (single-direction routing dropped it all at a few points).
				int nbs[8];
				double wts[8];
				int cnt = 0;
				double wsum = 0.0;
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = x + dx, zz = z + dz;
						if ((dx == 0 && dz == 0) || xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
							continue;
						}
						const int j = zz * nx + xx;
						const double L = (dx != 0 && dz != 0 ? Math::SQRT2 : 1.0) * c;
						const double g = (s_top[i] - s_top[j]) / L;
						if (g > 0.0) {
							nbs[cnt] = j;
							wts[cnt] = TerrainDMath::pow(g, 1.1) * (dx != 0 && dz != 0 ? 0.354 : 0.5); // contour length
							wsum += wts[cnt];
							cnt++;
						}
					}
				}
				if (cnt == 0) {
					continue; // a hollow in the ice surface: the load goes englacial and leaves in the meltwater
				}
				for (int q = 0; q < cnt; q++) {
					debris[nbs[q]] += debris[i] * wts[q] / wsum;
					carried[nbs[q]] |= uint8_t(on_ice || carried[i]);
				}
			}
			// Each margin cell's debris spread along the margin (the ice edge wanders a little over the stand), then
			// laid as a cone at the angle of repose, V = pi r^2 t / 3 with t = r tan(repose); cones merge by maximum.
			LocalVector<double> spread;
			spread.resize(n);
			for (int pass = 0; pass < 2; pass++) {
				for (int i = 0; i < n; i++) {
					spread[i] = dep[i];
				}
				for (int z = 1; z < ny - 1; z++) {
					for (int x = 1; x < nx - 1; x++) {
						const int i = z * nx + x;
						if (dep[i] <= 0.0) {
							continue;
						}
						double sum = 0.0, w = 0.0;
						for (int dz = -1; dz <= 1; dz++) {
							for (int dx = -1; dx <= 1; dx++) {
								const int j = i + dz * nx + dx;
								if (dep[j] > 0.0) {
									sum += dep[j];
									w += 1.0;
								}
							}
						}
						spread[i] = sum / w;
					}
				}
				for (int i = 0; i < n; i++) {
					dep[i] = spread[i];
				}
			}
			LocalVector<double> top;
			top.resize(n);
			memcpy(top.ptr(), h.ptr(), sizeof(double) * n);
			for (int i = 0; i < n; i++) {
				if (dep[i] <= 0.0) {
					continue;
				}
				last_moraine_volume += dep[i];
				const double t = TerrainDMath::pow(3.0 * dep[i] * repose * repose / Math::PI, 1.0 / 3.0);
				const int rc = int(Math::ceil(t / repose / c));
				const int x = i % nx, z = i / nx;
				for (int zz = MAX(z - rc, 0); zz <= MIN(z + rc, ny - 1); zz++) {
					for (int xx = MAX(x - rc, 0); xx <= MIN(x + rc, nx - 1); xx++) {
						const int j = zz * nx + xx;
						if (sp.b.outlet && sp.b.outlet[j]) {
							continue;
						}
						const double d = Math::sqrt(double((xx - x) * (xx - x) + (zz - z) * (zz - z))) * c;
						top[j] = MAX(top[j], h[i] + t - repose * d);
					}
				}
			}
			till_cover.resize(n);
			for (int i = 0; i < n; i++) {
				till_cover[i] = float(MAX(top[i] - h[i], 0.0)); // for the ground material: till
				if (top[i] > h[i]) {
					sed[i] += top[i] - h[i]; // till: loose, soil on it
					h[i] = top[i];
				}
			}
		}
		last_glacial_eroded = real_t(glac.eroded_max);
		last_glacial_ice_area = real_t(glac.ice_area);
		last_glacial_residual = real_t(glac.residual);
		last_glacial_outer = glac.outer_steps;
		glacial_ice.resize(n);
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				glacial_ice[z * nx + x] = float(glac.ice_at(x, z, cell_size));
			}
		}
		// Ice-worn rock: where the last glaciers flowed and how much rock they wore, for the detail shader
		// (terrain_ice_flow: rg the flow direction in xz, b the wear). Ice flows down its surface (bed + ice),
		// smoothed over the ice grid; wear is the last glaciation's erosion, full at 20 m.
		{
			const std::vector<double> &worn = glac.get_total();
			Vector<uint8_t> bytes;
			bytes.resize(n * 4);
			uint8_t *w = bytes.ptrw();
			bool any = false;
			const int k = MAX(1, int(Math::round(64.0 / double(cell_size))));
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					const int i = z * nx + x;
					auto surf = [&](int xx, int zz) {
						xx = CLAMP(xx, 0, nx - 1);
						zz = CLAMP(zz, 0, ny - 1);
						return h[zz * nx + xx] + double(glacial_ice[zz * nx + xx]);
					};
					double fx = -(surf(x + k, z) - surf(x - k, z));
					double fz = -(surf(x, z + k) - surf(x, z - k));
					const double fl = Math::sqrt(fx * fx + fz * fz);
					double wear = worn.size() == size_t(n) ? CLAMP(worn[i] / 20.0, 0.0, 1.0) : 0.0;
					if (fl < 1e-6) {
						wear = 0.0;
						fx = 1.0;
						fz = 0.0;
					} else {
						fx /= fl;
						fz /= fl;
					}
					any = any || wear > 0.0;
					w[i * 4 + 0] = uint8_t(CLAMP(Math::round((fx * 0.5 + 0.5) * 255.0), 0.0, 255.0));
					w[i * 4 + 1] = uint8_t(CLAMP(Math::round((fz * 0.5 + 0.5) * 255.0), 0.0, 255.0));
					w[i * 4 + 2] = uint8_t(Math::round(wear * 255.0));
					w[i * 4 + 3] = 255;
				}
			}
			if (any && ice_worn_detail) {
				Ref<Image> img = Image::create_from_data(nx, ny, false, Image::FORMAT_RGBA8, bytes);
				if (ice_flow_texture.is_valid() && ice_flow_texture->get_width() == nx && ice_flow_texture->get_height() == ny) {
					ice_flow_texture->update(img);
				} else {
					ice_flow_texture = ImageTexture::create_from_image(img);
				}
			} else {
				ice_flow_texture.unref();
			}
		}
		scree_pass();
		meander_pass();
		outwash_pass();
		unfilled.resize(n);
		memcpy(unfilled.ptr(), h.ptr(), sizeof(double) * n);
	} else {
		scree_pass();
		meander_pass();
		outwash_pass();
	}
	last_glacial_msec = real_t(double(glacial_usec) / 1000.0);
	sill_cells.clear();
	if (!sill_fine.is_empty()) {
		sill_cells.resize(n);
		for (int i = 0; i < n; i++) {
			sill_cells[i] = float(sill_fine[i]);
		}
	}
	inflow_cells.clear();
	if (!water_fine.is_empty()) {
		inflow_cells.resize(n);
		for (int i = 0; i < n; i++) {
			inflow_cells[i] = float(water_fine[i]);
		}
	}
	hardness.clear();
	if (strata_enabled) {
		if (levels > 0) {
			strata_prepare(nx, ny, cell_size);
		}
		// The rock at the surface everywhere (the bands as they crop out, on hillslopes too).
		hardness.resize(n);
		strata_shift.resize(n);
		for (int i = 0; i < n; i++) {
			hardness[i] = float(strata_weight(h[i] - up[i] * strata_time + strata_offset[i]));
			strata_shift[i] = float(strata_offset[i] - up[i] * strata_time);
		}
	} else {
		strata_shift.clear();
	}
	{
		MutexLock lock(spring_mutex);
		spring_cache_valid = false;
	}
	// Abandoned slots on the fans: the single-direction rivers switch cells from step to step on a depositing
	// surface and each leaves a one-cell trench in the toe (a channel the river has since left). Real fans backfill
	// abandoned channels (avulsion, Bryant et al. 1995; Jerolmack and Paola 2007). A cell on alluvium lower than six
	// or more of its eight neighbours by half a metre, carrying less than a river's area, fills to the median of its
	// neighbours (an edge-keeping filter: steps and scarps stay). Two passes.
	last_slots_filled = 0;
	if (result_deposition && fan_backfill) {
		const double river_area = 1.0e5;
		for (int pass = 0; pass < 2; pass++) {
			for (int z = 1; z < ny - 1; z++) {
				for (int x = 1; x < nx - 1; x++) {
					const int i = z * nx + x;
					if (sed[i] < 0.3 || area[i] >= river_area || (!meander_cell.is_empty() && meander_cell[i])) {
						continue;
					}
					double nb[8];
					int k = 0, higher = 0;
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							if (dx == 0 && dz == 0) {
								continue;
							}
							nb[k] = h[i + dz * nx + dx];
							higher += nb[k] > h[i] + 0.5 ? 1 : 0;
							k++;
						}
					}
					if (higher < 6) {
						continue;
					}
					std::sort(nb, nb + 8);
					const double med = 0.5 * (nb[3] + nb[4]);
					sed[i] += med - h[i];
					h[i] = med;
					last_slots_filled++;
				}
			}
		}
	}
	if (imported) {
		route_kept(h);
	} else {
		sp.route();
	}
	if (!unfilled.is_empty()) {
		// The basins the ice wore stay: the receivers and areas come from the filled surface (water crosses the
		// lakes), the ground and its sediment go back to what the ice left. Other hollows stay filled.
		LocalVector<uint8_t> seen;
		seen.resize(n);
		memset(seen.ptr(), 0, n);
		LocalVector<int32_t> part;
		for (int s0 = 0; s0 < n; s0++) {
			if (seen[s0] || h[s0] - unfilled[s0] <= 0.0) {
				continue;
			}
			part.clear();
			part.push_back(s0);
			seen[s0] = 1;
			bool iced = false;
			for (uint32_t q = 0; q < part.size(); q++) {
				const int32_t c = part[q];
				iced = iced || glacial_ice[c] > 1.0f;
				const int cx = c % nx, cz = c / nx;
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = cx + dx, zz = cz + dz;
						if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
							continue;
						}
						const int j = zz * nx + xx;
						if (!seen[j] && h[j] - unfilled[j] > 0.0) {
							seen[j] = 1;
							part.push_back(j);
						}
					}
				}
			}
			if (!iced) {
				continue;
			}
			// Since the ice left (outwash_age years), its meltwater and the rivers after it have filled the basin from
			// the bottom up: 0.5 mm a year off a 10 km² catchment (glaciated Alpine catchments yield 0.2 to several mm a
			// year; Hallet et al. 1996, Hinderer 2001), rising with area as A^0.3 since the big valleys rework the ice's
			// own deposits (paraglacial yield; Church and Slaymaker 1989). A big valley's trough fills to a flat floor
			// (Lauterbrunnen, Yosemite), a cirque's small bare catchment leaves its lake.
			double level = -1e30;
			if (outwash_age > 0.0) {
				double catchment = 0.0, lo = 1e30, hi = -1e30;
				for (int32_t q : part) {
					catchment = MAX(catchment, sp.b.area[q]);
					lo = MIN(lo, unfilled[q]);
					hi = MAX(hi, h[q]);
				}
				const double budget = catchment * 0.0005 * TerrainDMath::pow(catchment / 1.0e7, 0.3) * outwash_age;
				auto vol = [&](double L) {
					double v = 0.0;
					for (int32_t q : part) {
						v += MAX(MIN(L, h[q]) - unfilled[q], 0.0);
					}
					return v * double(cell_size) * double(cell_size);
				};
				if (vol(hi) <= budget) {
					level = hi;
				} else {
					double a0 = lo, a1 = hi;
					for (int it = 0; it < 40; it++) {
						const double m = 0.5 * (a0 + a1);
						(vol(m) < budget ? a0 : a1) = m;
					}
					level = a0;
				}
				print_verbose(vformat("TerrainGenerator3D: ice-worn basin of %d cells, catchment %.2f km2, floor %.0f m, rim %.0f m, filled to %.0f m.", int(part.size()), catchment * 1.0e-6, lo, hi, level));
			}
			for (int32_t cc : part) {
				const double keep = MAX(unfilled[cc], MIN(level, h[cc]));
				sed[cc] = MAX(sed[cc] - (h[cc] - keep), 0.0);
				h[cc] = keep;
			}
		}
	}
	sp.b.erodibility_scale = nullptr;
	sp.b.talus_cell = nullptr;
	sp.b.hard_depth = nullptr;
	sp.b.diffusion_scale = nullptr;
	last_steps = nest_up ? MAX(levels, 1) * refine_steps : (levels > 0 ? steps + levels * refine_steps : steps);
	result_strata_time = strata_time;
	last_deposition_passes = sp.deposition_pass_total;
	last_coarse_levels = levels;
	last_change = real_t(change);

	double hmax = sea_level;
	for (int i = 0; i < n; i++) {
		hmax = MAX(hmax, h[i]);
	}
	progress.step(RTR("Ground"), 64);
	// A nest takes the parent's relief scale, so its ground meets the parent's at the edges.
	const double scale = nest_up ? nest_scale : ((max_height > 0.0 && hmax > sea_level && !imported) ? (double(max_height) - sea_level) / (hmax - sea_level) : 1.0);
	result_scale = scale;

	result_min = float(sea_level + height_offset);
	result_max = float(sea_level + (hmax - sea_level) * scale + height_offset);
	heights.resize(n);
	crest_baked.store(false, std::memory_order_release);
	crest_weight.clear();
	crest_rock.clear();
	drainage.resize(n);
	sediment.resize(n);
	uplift_field.resize(n);
	for (int i = 0; i < n; i++) {
		heights[i] = float(sea_level + (h[i] - sea_level) * scale + height_offset);
		drainage[i] = float(area[i]);
		sediment[i] = float(sed[i] * scale);
		uplift_field[i] = float(up[i] * 1.0e3);
	}
	// Knobs of soft ground one cell wide (a node over three or four of its side neighbours): on the node grid a hill can
	// be no narrower than a cell, its flanks reaching the neighbours' level within half a cell either way, so at the
	// critical slope it can rise talus x cell / 2 over them. Knobs beside a channel (strata_channel_area) are the river's own form and stay. The solver's own limit is the full receiver distance
	// (talus x cell), which let isolated nodes on the valley floor, held up by uplift against diffusion (a peak's
	// discrete Laplacian, 4 dh / dx^2, is half a continuum hill's curvature), stand twice that: a chain of 14 m spikes
	// one cell wide that the cubic reconstruction drew as steep cones, past the cliff relief's 50 degrees. Features
	// under two cells are below the grid's Nyquist limit. Hard rock keeps its walls and stacks.
	result_spikes_capped = 0;
	if (knob_limit && critical_slope > 0.0 && nx > 2 && ny > 2) {
		const double cap = TerrainDMath::tan(Math::deg_to_rad(double(critical_slope))) * double(cell_size) * 0.5 * scale;
		const double channel_area = MAX(double(strata_channel_area), 2.0 * double(cell_size) * double(cell_size));
		LocalVector<float> h0;
		h0.resize(heights.size());
		memcpy(h0.ptr(), heights.ptr(), sizeof(float) * heights.size());
		int capped = 0;
		for (int z = 1; z < ny - 1; z++) {
			for (int x = 1; x < nx - 1; x++) {
				const int i = z * nx + x;
				if (!hardness.is_empty() && hardness[i] >= 0.5f) {
					continue; // hard rock stands in walls and stacks (strata_cliff_angle)
				}
				bool by_channel = false; // a knob on a channel's bank is the river's own form (a gorge's wall, a lip)
				for (int dz = -1; dz <= 1 && !by_channel; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						if (double(area[i + dz * nx + dx]) >= channel_area) {
							by_channel = true;
							break;
						}
					}
				}
				if (by_channel) {
					continue;
				}
				// A knob: one cell wide and at most two long, so over three or all four of its side neighbours. Its
				// rise counts over the highest of those it stands over; a longer crest (a wall, a lake's rim) is over
				// two and keeps its height.
				const float nb[4] = { h0[i - 1], h0[i + 1], h0[i - nx], h0[i + nx] };
				int below = 0;
				float side = -1e30f;
				for (int k = 0; k < 4; k++) {
					if (nb[k] < h0[i] - float(cap)) {
						below++;
						side = MAX(side, nb[k]);
					}
				}
				if (below >= 3) {
					heights[i] = side + float(cap);
					capped++;
				}
			}
		}
		result_spikes_capped = capped;
	}
	// The meandered channels into the same heights: their floodplain level scaled like the ground, their depth kept.
	for (Channel &ch : channels) {
		if (ch.braid_thread || !ch.braid.is_empty()) {
			continue; // relative to the floor
		}
		for (uint32_t k = 0; k < ch.bed.size(); k++) {
			const double plain = double(ch.bed[k]) + double(ch.dep[k]);
			ch.bed[k] = real_t(sea_level + (plain - sea_level) * scale + height_offset - double(ch.dep[k]));
		}
	}
	// Loose fill cannot stand steeper than its critical slope: what the solver left on such ground (deposits on hard
	// sill cells that do not wear, then faces cut below them) is rock with scree, not soil. Faded from 85% to 110%
	// of the critical gradient, as the geology fades soil (otherwise a 74 degree bar face read as 390 m of soil and
	// grew grass and conifers).
	if (critical_slope > 0.0) {
		const double cs = TerrainDMath::tan(Math::deg_to_rad(double(critical_slope)));
		LocalVector<float> keep;
		keep.resize(n);
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				const int i = z * nx + x;
				const double gx = (heights[z * nx + MIN(x + 1, nx - 1)] - heights[z * nx + MAX(x - 1, 0)]) / (double(MIN(x + 1, nx - 1) - MAX(x - 1, 0)) * cell_size);
				const double gz = (heights[MIN(z + 1, ny - 1) * nx + x] - heights[MAX(z - 1, 0) * nx + x]) / (double(MIN(z + 1, ny - 1) - MAX(z - 1, 0)) * cell_size);
				const double t = CLAMP((Math::sqrt(gx * gx + gz * gz) - 0.85 * cs) / (0.25 * cs), 0.0, 1.0);
				keep[i] = float(1.0 - t * t * (3.0 - 2.0 * t));
			}
		}
		for (int i = 0; i < n; i++) {
			sediment[i] *= keep[i];
			sed[i] *= double(keep[i]);
		}
	}
	progress.step(RTR("Alluvium"), 66);
	_alluvium_reach();

	progress.step(RTR("Coast"), 68);
	// Seabed and beaches below and along the coast.
	LocalVector<float> pre_coast; // the meandered channels follow what the coast and the lakes do to the ground
	if (!channels.is_empty()) {
		pre_coast = heights;
	}
	const uint64_t tw = OS::get_singleton()->get_ticks_usec();
	if (has_sea) {
		_shape_coast(sea_mask);
	}
	sea_bottom = result_min;
	for (int i = 0; i < n; i++) {
		sea_bottom = MIN(sea_bottom, heights[i]);
	}

	progress.step(RTR("Geology"), 70);
	// Geology (soil, rock, talus) from the final ground, and the receivers for the rivers.
	receivers.resize(n);
	memcpy(receivers.ptr(), rec.ptr(), sizeof(int32_t) * n);
	channel_area.resize(n);
	TerrainGeology::d8_area(n, receivers.ptr(), stack.ptr(), double(cell_size) * cell_size, channel_area.ptr());
	// Rain and snowmelt from the climate (before the lakes, whose balance takes the mean runoff).
	progress.step(RTR("Runoff"), 72);
	_bake_runoff(sea_mask);
	// Lakes behind natural dams (they change the ground, so before the geology).
	progress.step(RTR("Lakes"), 74);
	_make_lakes(sea_mask);
	// The ground's grid is final from here (the touch-ups bake it again).
	_bake_crest_weight();
	if (!pre_coast.is_empty()) {
		// Oxbows move with the ground under them. A reach's floodplain runs evenly between the final ground at its two
		// ends (detail included), so the channel meets the river's course above and below it exactly: the water may
		// not climb out of it.
		chan_buckets.clear();
		for (Channel &ch : channels) {
			if (!ch.braid.is_empty()) {
				// The plain's water surface on the final floor, never rising downstream.
				// (the closest non-rising profile to the floor's, by pooling adjacent violators: a plain min dropped
				// the surface under a bump all the way down).
				const uint32_t np = ch.points.size();
				ch.stage.resize(np);
				LocalVector<double> val, wt;
				LocalVector<uint32_t> len;
				for (uint32_t k = 0; k < np; k++) {
					val.push_back(double(_ground(ch.points[k].x, ch.points[k].y)) + ch.stage_rel[k]);
					wt.push_back(1.0);
					len.push_back(1);
					while (val.size() > 1 && val[val.size() - 1] > val[val.size() - 2]) {
						const uint32_t a = val.size() - 2, b = val.size() - 1;
						val[a] = (val[a] * wt[a] + val[b] * wt[b]) / (wt[a] + wt[b]);
						wt[a] += wt[b];
						len[a] += len[b];
						val.resize(b);
						wt.resize(b);
						len.resize(b);
					}
				}
				for (uint32_t blk = 0, k = 0; blk < val.size(); blk++) {
					for (uint32_t t = 0; t < len[blk]; t++) {
						ch.stage[k++] = real_t(val[blk]);
					}
				}
				continue;
			}
			if (ch.braid_thread) {
				// The thread lies in the floor's relief: its bed the final ground there plus that relief, never rising.
				const uint32_t last = ch.points.size() - 1;
				const real_t step = 0.0005f * ch.points[0].distance_to(ch.points[MIN(last, 1u)]);
				for (uint32_t k = 0; k <= last; k++) {
					ch.bed[k] = _ground(ch.points[k].x, ch.points[k].y) + ch.bed[k] - ch.dep[k] * 0.6f;
					if (k > 0) {
						ch.bed[k] = MIN(ch.bed[k], ch.bed[k - 1] - step);
					}
				}
				continue;
			}
			if (!ch.reach) {
				for (uint32_t k = 0; k < ch.bed.size(); k++) {
					ch.bed[k] += _sample(heights, ch.points[k].x, ch.points[k].y) - _sample(pre_coast, ch.points[k].x, ch.points[k].y);
				}
				continue;
			}
			const uint32_t last = ch.points.size() - 1;
			const real_t g0 = _ground(ch.points[0].x, ch.points[0].y);
			real_t g1 = _ground(ch.points[last].x, ch.points[last].y);
			g1 = MIN(g1, g0);
			real_t len = 0.0, run = 0.0;
			for (uint32_t k = 1; k <= last; k++) {
				len += ch.points[k].distance_to(ch.points[k - 1]);
			}
			for (uint32_t k = 0; k <= last; k++) {
				if (k > 0) {
					run += ch.points[k].distance_to(ch.points[k - 1]);
				}
				ch.bed[k] = Math::lerp(g0, g1, run / MAX(len, real_t(1e-3))) - ch.dep[k];
			}
		}
		_bucket_channels();
	}
	uint64_t water_usec = OS::get_singleton()->get_ticks_usec() - tw;
	soil.resize(n);
	rock.resize(n);
	talus.resize(n);
	TerrainGeology::Params gp;
	gp.nx = nx;
	gp.ny = ny;
	gp.dx = cell_size;
	gp.erodibility = erodibility;
	gp.area_exponent = area_exponent;
	gp.diffusion = hillslope_diffusion;
	gp.critical_slope = sp.p.talus > 0.0 ? sp.p.talus : 10.0;
	gp.soil_production = soil_production * 1.0e-3;
	gp.soil_scale = soil_depth_scale;
	gp.soil_max = max_soil_depth;
	gp.repose = TerrainDMath::tan(Math::deg_to_rad(double(talus_angle)));
	gp.talus_reach = talus_reach;
	double umax = 0.0;
	for (int i = 0; i < n; i++) {
		umax = MAX(umax, up[i]);
	}
	gp.steepness_ref = MAX(umax / MAX(double(erodibility), 1e-12), 1e-6);
	TerrainGeology::compute(gp, heights.ptr(), drainage.ptr(), sediment.ptr(), receivers.ptr(), stack.ptr(), soil.ptr(), rock.ptr(), talus.ptr());
	// The scree the walls shed (scree_age) is scree at the surface, a metre of it full: it reads as scree to the
	// material and to plant rules, however the solver's sediment has it.
	if (scree_cover.size() == uint32_t(n)) {
		for (int i = 0; i < n; i++) {
			const float t = CLAMP(scree_cover[i], 0.0f, 1.0f);
			talus[i] = MAX(talus[i], t * t * (3.0f - 2.0f * t));
		}
	}
	// Fall sorting along each talus apron (Kirkby and Statham 1975; Statham 1976): the bigger the block, the further it
	// runs, so the apron coarsens from fines at its apex under the wall to boulders at its toe. Per cell, how far it
	// lies down its run: the distance from the apron's top along the receivers over that plus the distance on to the
	// apron's end, 0 at the apex and 1 at the toe. RockField3D grades its stones by it (get_scree_sorting).
	{
		scree_sorting.resize(n);
		const real_t tmin = 0.3f;
		LocalVector<float> run, rem;
		run.resize(n);
		rem.resize(n);
		for (int i = 0; i < n; i++) {
			run[i] = 1e30f;
			rem[i] = 0.0f;
		}
		auto step_len = [&](int a, int b) {
			const int ax = a % nx, az = a / nx, bx = b % nx, bz = b / nx;
			return float(cell_size * ((ax != bx && az != bz) ? Math::SQRT2 : 1.0));
		};
		for (int k = n - 1; k >= 0; k--) { // donors first
			const int i = stack[k];
			if (talus[i] < tmin) {
				continue;
			}
			if (run[i] >= 1e29f) {
				run[i] = 0.0f; // nothing above it on the apron: the apex
			}
			const int r = receivers[i];
			if (r != i && talus[r] >= tmin) {
				run[r] = MIN(run[r], run[i] + step_len(i, r));
			}
		}
		for (int k = 0; k < n; k++) { // receivers first
			const int i = stack[k];
			if (talus[i] < tmin) {
				continue;
			}
			const int r = receivers[i];
			rem[i] = (r != i && talus[r] >= tmin) ? rem[r] + step_len(i, r) : 0.5f * float(cell_size);
		}
		for (int i = 0; i < n; i++) {
			scree_sorting[i] = talus[i] < tmin ? 0.0f : run[i] / MAX(run[i] + rem[i], 1e-3f);
		}
	}
	Ref<Image> geo = get_geology_image();
	if (geology_texture.is_valid() && geology_texture->get_width() == nx && geology_texture->get_height() == ny) {
		geology_texture->update(geo);
	} else {
		geology_texture = ImageTexture::create_from_image(geo);
	}
	const uint64_t tr = OS::get_singleton()->get_ticks_usec();
	progress.step(RTR("Rivers"), 76);
	_route_rivers();
	channels_generated = channels;
	_cut_tails();
	progress.step(RTR("Waterfalls"), 78);
	_bake_lips();
	water_usec += OS::get_singleton()->get_ticks_usec() - tr;
	last_water_msec = double(water_usec) / 1000.0;
	// The late stages' times in the verbose log (which pass grows with the world's area).
	uint64_t stage_t = OS::get_singleton()->get_ticks_usec();
	auto stage_done = [&](const char *p_name) {
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		print_verbose(vformat("TerrainGenerator3D: %s %.0f ms (%.0f ms since the start).", p_name, double(now - stage_t) / 1000.0, double(now - t0) / 1000.0));
		stage_t = now;
	};
	stage_done("rivers");
	// With brushes or sculpt layers the touch-up pass below bakes the spray and the sky again over the whole world
	// (nothing between reads them): baked once, there.
	LocalVector<TerrainBrush3D *> brushes;
	progress.step(RTR("Brushes"), 80);
	_brushes(brushes);
	LocalVector<TerrainRiver3D *> drawn;
	_drawn_river_nodes(drawn);
	const bool touch_ups_follow = !brushes.is_empty() || !drawn.is_empty();
	_bake_detail_keep();
	stage_done("detail keep");
	if (!touch_ups_follow) {
		progress.step(RTR("Waterfall spray"), 82); // the falls traced down their faces: long on a large world
		_bake_spray();
		stage_done("spray");
	}
	_publish_globals();
	stage_done("globals");
	progress.step(RTR("Erosion tiles"), 92);
	_erode_tiles();
	stage_done("droplet tiles");
	// The rivers' channels, on the ground the droplets left (they run on the ground without channels, and fill or
	// cut metres along a valley: a channel cut before them stood in a trench or on a ridge of their deposits).
	{
		const uint32_t before = channels.size();
		_cut_river_channels();
		for (uint32_t i = before; i < channels.size(); i++) {
			channels_generated.push_back(channels[i]);
		}
	}
	stage_done("river channels");
	// On demand tiles: the whole-world stages below read the ground without their cut (_droplets_skipped).
	tile_far_pass = true;
	_bake_tile_flow_texture();
	stage_done("tile flow texture");
	progress.step(RTR("Dunes"), 94);
	_build_dunes();
	stage_done("dunes");
	_build_sand_sea();
	stage_done("sand sea");
	progress.step(RTR("Springs"), 96);
	_place_springs();
	stage_done("springs");
	_carve_oases();
	stage_done("oases");
	_build_lobes();
	stage_done("lobes");
	progress.step(RTR("Sky"), 98);
	// After the tiles: the sky is read from the final ground.
	if (!touch_ups_follow) {
		_bake_sky();
		stage_done("sky");
	}
	tile_far_pass = false;
	_publish_globals();
	stage_done("globals");
	// The touch-ups start from this ground and water.
	heights_generated = heights;
	receivers_generated = receivers;
	channel_area_generated = channel_area;
	water_body_generated = water_body;
	lakes_generated = lake_info;
	touch_mask.clear();
	touch_flat.clear();
	drawn_rivers.clear();
	drawn_lift.clear();
	sculpt_fine.clear();
	sculpt_nodes.clear();
	last_touch_cells = 0;
	last_touch_lakes = 0;
	if (touch_ups_follow) {
		_touch_up();
		_bake_crest_weight();
	}
	last_generate_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	_result_changed();
	emit_signal(SNAME("generated"));
	if (nest_up) {
		nest_up->_nest_add(this);
		nest_parent_id = nest_up->get_instance_id();
		nest_up->_nest_notify(false);
	}
	return true;
}

void TerrainGenerator3D::clear_result() {
	_result_changed();
	emit_signal(SNAME("changing"));
	holes.clear(); // After those who read them on workers have stopped.
	_clear_layers();
	_result_changed();
}

String TerrainGenerator3D::get_result_key() const {
	String layers;
	{
		MutexLock lock(result_key_mutex); // A second caller waits for the first one's work.
		const uint32_t serial = result_serial.get();
		// For tests: worked out anew each time, and compared.
		static const bool check = OS::get_singleton()->get_environment("BERLENGA_RESULT_KEY_CHECK") == "1";
		if (result_key_for != serial || check) {
			WorldCacheKey key("terrain_result_layers");
			_hash_layers([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
			const String now = key.finish();
			ERR_FAIL_COND_V_MSG(result_key_for == serial && now != result_key, now, "The terrain's layers changed without _result_changed().");
			result_key = now;
			result_key_for = serial;
		}
		layers = result_key;
	}
	WorldCacheKey key("terrain_result");
	_hash_place([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
	const CharString l = layers.utf8();
	key.bytes(l.get_data(), l.length());
	for (const TerrainGenerator3D *nest : nest_list) {
		key.value(nest->nest_w_world);
		const CharString n = nest->get_result_key().utf8();
		key.bytes(n.get_data(), n.length());
	}
	return key.finish();
}

// Every grid and layer of the result. generate() starts from here too: the ground reads the late stages' layers
// (droplet tiles, dunes, sand sea, lobes, touch-ups), which would otherwise still hold the last run's while the
// early stages of this one read the ground, so a Generate came out differently from the same settings opened anew.
void TerrainGenerator3D::_clear_layers() {
	dune_cover_dirty = true;
	dune_sand.clear();
	dune_plants.clear();
	dune_cover.clear();
	dune_water_table.clear();
	dune_nx = dune_nz = 0;
	sea_sand.clear();
	sea_cover.clear();
	sea_mask.clear();
	nebkhas.clear();
	neb_buckets.clear();
	neb_bx = neb_bz = 0;
	sea_nx = sea_nz = 0;
	oases.clear();
	springs_found.clear();
	lobes.clear();
	lobe_buckets.clear();
	lobe_bx = lobe_bz = 0;
	{
		MutexLock lock(spring_mutex);
		spring_cache.clear();
		spring_cache_valid = false;
	}
	sculpt_fine.clear();
	sculpt_nodes.clear();
	nx = 0;
	ny = 0;
	heights.clear();
	sky_vis.clear();
	sky_horizon.clear();
	sky_sh.clear();
	sky_nx = sky_ny = 0;
	drainage.clear();
	sediment.clear();
	alluvium_reach.clear();
	inflow_cells.clear();
	sill_cells.clear();
	glacial_ice.clear();
	channels.clear();
	chan_buckets.clear();
	channel_of_cell.clear();
	river_stage.clear();
	river_cut_half.clear();
	river_snap.clear();
	river_course.clear();
	river_course_to.clear();
	river_course_stage.clear();
	lips.clear();
	lips_rivers.clear();
	lip_buckets.clear();
	uplift_field.clear();
	soil.clear();
	rock.clear();
	talus.clear();
	scree_sorting.clear();
	beach.clear();
	coast_exposure.clear();
	receivers.clear();
	channel_area.clear();
	water_body.clear();
	water_depth.clear();
	lake_rim.clear();
	lake_rim_weight.clear();
	river_receivers.clear();
	river_area.clear();
	lake_info.clear();
	runoff_fields.clear();
	runoff_n = 0;
	flow_index.clear();
	flows.clear();
	has_sea = false;
	tile_delta.clear();
	tile_input.clear();
	tile_flow.clear();
	tile_deposit.clear();
	tile_lazy = false;
	tile_lazy_id++;
	{
		MutexLock lock(tile_pool_lock);
		tile_raws.clear();
		tile_blocks.clear();
	}
	tile_flow_texture.unref();
	heights_generated.clear();
	crest_baked.store(false, std::memory_order_release);
	crest_weight.clear();
	crest_rock.clear();
	receivers_generated.clear();
	channel_area_generated.clear();
	water_body_generated.clear();
	lakes_generated.clear();
	channels_generated.clear();
	touch_mask.clear();
	touch_flat.clear();
}

// Catmull-Rom bicubic between grid nodes (interpolating, so every node keeps its eroded height), clamped at the
// borders. NaN outside the rectangle.
float TerrainGenerator3D::_sample(const LocalVector<float> &p_grid, real_t p_x, real_t p_z) const {
	if (nx < 2 || ny < 2 || p_grid.size() != uint32_t(nx * ny)) {
		return Math::NaN;
	}
	const Rect2 &rect = result_rect;
	const real_t gx = (p_x - rect.position.x) / result_cell;
	const real_t gz = (p_z - rect.position.y) / result_cell;
	const real_t eps = 1.0e-4;
	if (gx < -eps || gz < -eps || gx > nx - 1 + eps || gz > ny - 1 + eps) {
		return Math::NaN;
	}
	const int ix = CLAMP(int(Math::floor(gx)), 0, nx - 2);
	const int iz = CLAMP(int(Math::floor(gz)), 0, ny - 2);
	const real_t fx = CLAMP(gx - ix, real_t(0.0), real_t(1.0));
	const real_t fz = CLAMP(gz - iz, real_t(0.0), real_t(1.0));
	auto at = [&](int x, int z) -> real_t {
		return p_grid[CLAMP(z, 0, ny - 1) * nx + CLAMP(x, 0, nx - 1)];
	};
	auto cr = [](real_t p0, real_t p1, real_t p2, real_t p3, real_t t) -> real_t {
		return p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
	};
	real_t rows[4];
	for (int k = 0; k < 4; k++) {
		const int z = iz - 1 + k;
		rows[k] = cr(at(ix - 1, z), at(ix, z), at(ix + 1, z), at(ix + 2, z), fx);
	}
	return float(cr(rows[0], rows[1], rows[2], rows[3], fz));
}

// Alluvium depth (capped at the ALLUVIUM_FADE metres over which the detail fades) carried out past the deposit,
// losing all of it over 3/8 of the detail's longest wavelength: the toe of a fan, where the deposit thins to a few
// decimetres over a wide convex slope, would otherwise get the bedrock gullies at nearly full depth, all running
// down the same slope side by side. A two-pass
// chamfer distance (Borgefors 1986), so it costs two sweeps of the grid.
static constexpr float ALLUVIUM_FADE = 0.5f;

void TerrainGenerator3D::_alluvium_reach() {
	alluvium_reach.clear();
	if (!result_deposition || sediment.size() != uint32_t(nx * ny) || nx < 2 || ny < 2) {
		return;
	}
	const int n = nx * ny;
	alluvium_reach.resize(n);
	for (int i = 0; i < n; i++) {
		alluvium_reach[i] = MIN(MAX(sediment[i], 0.0f), ALLUVIUM_FADE);
	}
	// River channels across the floor keep little alluvium themselves (they are where it moves): a plateau of two
	// cells first, so a channel and its banks inside a deposit count as the deposit, then the fall-off.
	{
		const int rad = MAX(1, int(Math::round(32.0 / double(cell_size))));
		LocalVector<float> row_max;
		row_max.resize(n);
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				float v = 0.0f;
				for (int k = MAX(0, x - rad); k <= MIN(nx - 1, x + rad); k++) {
					v = MAX(v, alluvium_reach[z * nx + k]);
				}
				row_max[z * nx + x] = v;
			}
		}
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				float v = 0.0f;
				for (int k = MAX(0, z - rad); k <= MIN(ny - 1, z + rad); k++) {
					v = MAX(v, row_max[k * nx + x]);
				}
				alluvium_reach[z * nx + x] = v;
			}
		}
	}
	const float per_m = ALLUVIUM_FADE / float(MAX(double(detail_wavelength) * 0.375, double(cell_size)));
	const float a = per_m * float(cell_size);
	const float d = a * float(Math::SQRT2);
	float *r = alluvium_reach.ptr();
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			float v = r[z * nx + x];
			if (x > 0) {
				v = MAX(v, r[z * nx + x - 1] - a);
			}
			if (z > 0) {
				v = MAX(v, r[(z - 1) * nx + x] - a);
				if (x > 0) {
					v = MAX(v, r[(z - 1) * nx + x - 1] - d);
				}
				if (x < nx - 1) {
					v = MAX(v, r[(z - 1) * nx + x + 1] - d);
				}
			}
			r[z * nx + x] = v;
		}
	}
	for (int z = ny - 1; z >= 0; z--) {
		for (int x = nx - 1; x >= 0; x--) {
			float v = r[z * nx + x];
			if (x < nx - 1) {
				v = MAX(v, r[z * nx + x + 1] - a);
			}
			if (z < ny - 1) {
				v = MAX(v, r[(z + 1) * nx + x] - a);
				if (x < nx - 1) {
					v = MAX(v, r[(z + 1) * nx + x + 1] - d);
				}
				if (x > 0) {
					v = MAX(v, r[(z + 1) * nx + x - 1] - d);
				}
			}
			r[z * nx + x] = v;
		}
	}
}

namespace {
constexpr real_t LIP_BUCKET = 128.0; // m
constexpr real_t LIP_FACE = 3.0; // m the face takes from the lip's height to the foot's (three 1 m grid steps, so a face oblique to the grid does not alias into ribs)
constexpr real_t LIP_SIDE = 12.0; // m beside the held width over which the step fades into the slope
constexpr real_t GORGE_WALL = 2.0; // m over which a gorge wall rises from its floor to the ground beside it
constexpr real_t POOL_BAR = 1.4; // the tail bar reaches this many pool radii from the centre
constexpr real_t NOTCH_DROP = 25.0; // m: taller falls keep their face and get a notch at the lip instead of a step
constexpr real_t LIP_END = 8.0; // m before the lip and past the foot over which it fades
} // namespace

// The detail's crest weight at a grid node, from the node heights: low slope coherence (opposite slopes meeting) on
// convex ground. The quarter gradients' mean length over their mean (Kass and Witkin 1987) as in _ground_detail.
double TerrainGenerator3D::_crest_raw(int p_x, int p_z, double *r_rock) const {
	const real_t e = result_cell;
	double nh[3][3];
	for (int j = 0; j < 3; j++) {
		const int z = CLAMP(p_z - 1 + j, 0, ny - 1);
		for (int i = 0; i < 3; i++) {
			const int ni = z * nx + CLAMP(p_x - 1 + i, 0, nx - 1);
			nh[j][i] = double(heights[ni]) + (drawn_lift.is_empty() ? 0.0 : double(drawn_lift[ni])); // the ground's grid (_ground_base)
		}
	}
	double ngx = 0.0;
	double ngz = 0.0;
	double nlen = 0.0;
	for (int b = 0; b < 2; b++) {
		for (int a = 0; a < 2; a++) {
			const double qx = (nh[b][a + 1] - nh[b][a] + nh[b + 1][a + 1] - nh[b + 1][a]) / (2.0 * e);
			const double qz = (nh[b + 1][a] - nh[b][a] + nh[b + 1][a + 1] - nh[b][a + 1]) / (2.0 * e);
			ngx += 0.25 * qx;
			ngz += 0.25 * qz;
			nlen += 0.25 * Math::sqrt(qx * qx + qz * qz);
		}
	}
	if (r_rock) {
		// The crest's rocky share from its flanks' mean steepness. Soil-mantled ridges are rounded, convex hilltops
		// (creep: Gilbert 1909; Roering, Perron and Kirchner 2007); bedrock, and with it tors, pinnacles and broken
		// crest lines, comes out as hillslopes near their threshold, rock exposure rising steeply from about 30
		// degrees mean slope (DiBiase et al. 2012, San Gabriel Mountains; Heimsath et al. 2012). Full from 38.
		const double lo = TerrainDMath::tan(Math::deg_to_rad(30.0)), hi = TerrainDMath::tan(Math::deg_to_rad(38.0));
		const double r = CLAMP((nlen - lo) / (hi - lo), 0.0, 1.0);
		*r_rock = r * r * (3.0 - 2.0 * r);
	}
	const double c = CLAMP(nlen > 1e-9 ? (Math::sqrt(ngx * ngx + ngz * ngz) / nlen - 0.3) / 0.6 : 0.0, 0.0, 1.0);
	const double convex = -(nh[1][0] + nh[1][2] + nh[0][1] + nh[2][1] - 4.0 * nh[1][1]) / (4.0 * e);
	const double t = CLAMP(convex / 0.05, 0.0, 1.0);
	return (1.0 - c * c * (3.0 - 2.0 * c)) * t * t * (3.0 - 2.0 * t);
}

// The largest raw weight of the node and the nodes round it, so a summit standing between nodes has its full weight
// on all four.
double TerrainGenerator3D::_crest_node(int p_x, int p_z, double *r_rock) const {
	double m = 0.0, rk = 0.0;
	for (int dz = -1; dz <= 1; dz++) {
		for (int dx = -1; dx <= 1; dx++) {
			double r = 0.0;
			m = MAX(m, _crest_raw(CLAMP(p_x + dx, 0, nx - 1), CLAMP(p_z + dz, 0, ny - 1), &r));
			rk = MAX(rk, r);
		}
	}
	if (r_rock) {
		*r_rock = rk;
	}
	return m;
}

// The crest weight of every node, once the ground's grid is final: a sample then reads 16 values instead of working
// out 144 stencils. Exactly _crest_node's values, so the ground is the same either way.
void TerrainGenerator3D::_bake_crest_weight() {
	const int n = nx * ny;
	crest_baked.store(false, std::memory_order_release);
	if (nx < 2 || ny < 2 || heights.size() != uint32_t(n)) {
		crest_weight.clear();
		crest_rock.clear();
		return;
	}
	LocalVector<float> raw, raw_rock;
	raw.resize(n);
	raw_rock.resize(n);
	TerrainClimate::parallel_for(ny, [&](int z) {
		for (int x = 0; x < nx; x++) {
			double r = 0.0;
			raw[z * nx + x] = float(_crest_raw(x, z, &r));
			raw_rock[z * nx + x] = float(r);
		}
	});
	LocalVector<float> out, out_rock;
	out.resize(n);
	out_rock.resize(n);
	TerrainClimate::parallel_for(ny, [&](int z) {
		for (int x = 0; x < nx; x++) {
			float m = 0.0f, mr = 0.0f;
			for (int dz = -1; dz <= 1; dz++) {
				const int zz = CLAMP(z + dz, 0, ny - 1);
				for (int dx = -1; dx <= 1; dx++) {
					m = MAX(m, raw[zz * nx + CLAMP(x + dx, 0, nx - 1)]);
					mr = MAX(mr, raw_rock[zz * nx + CLAMP(x + dx, 0, nx - 1)]);
				}
			}
			out[z * nx + x] = m;
			out_rock[z * nx + x] = mr;
		}
	});
	if (crest_weight.size() == uint32_t(n) && crest_rock.size() == uint32_t(n)) {
		// In place: readers on other threads may hold the old storage's pointer.
		memcpy(crest_weight.ptr(), out.ptr(), sizeof(float) * n);
		memcpy(crest_rock.ptr(), out_rock.ptr(), sizeof(float) * n);
	} else {
		crest_weight = std::move(out);
		crest_rock = std::move(out_rock);
	}
	crest_baked.store(true, std::memory_order_release);
}

float TerrainGenerator3D::_ground_detail(real_t p_x, real_t p_z, LedgeProbe *r_ledge) const {
	const float base = _ground_base(p_x, p_z);
	if (!detail_enabled || detail_octaves <= 0 || detail_depth <= 0.0 || Math::is_nan(base)) {
		return base;
	}
	// Gradient of the simulated surface over a 3x3 stencil one grid cell wide, clamped inside the rectangle. The
	// four quarter gradients also give the coherence of the slope: their mean length over their mean (Kass and
	// Witkin 1987, Bigun and Granlund 1987). It is 1 on an even slope and falls towards 0 where opposite slopes meet
	// (crests, valley floors); the filter fades with it, so gullies do not notch a crest into a comb.
	const Rect2 &rect = result_rect;
	const real_t e = result_cell;
	const real_t xs[3] = { MAX(p_x - e, rect.position.x), p_x, MIN(p_x + e, rect.position.x + rect.size.x) };
	const real_t zs[3] = { MAX(p_z - e, rect.position.y), p_z, MIN(p_z + e, rect.position.y + rect.size.y) };
	double hs[3][3];
	for (int j = 0; j < 3; j++) {
		for (int i = 0; i < 3; i++) {
			hs[j][i] = (i == 1 && j == 1) ? double(base) : double(_ground_base(xs[i], zs[j]));
		}
	}
	double gx = 0.0;
	double gz = 0.0;
	double glen = 0.0;
	for (int j = 0; j < 2; j++) {
		for (int i = 0; i < 2; i++) {
			const double wx = MAX(double(xs[i + 1] - xs[i]), 1e-6);
			const double wz = MAX(double(zs[j + 1] - zs[j]), 1e-6);
			const double qx = (hs[j][i + 1] - hs[j][i] + hs[j + 1][i + 1] - hs[j + 1][i]) / (2.0 * wx);
			const double qz = (hs[j + 1][i] - hs[j][i] + hs[j + 1][i + 1] - hs[j][i + 1]) / (2.0 * wz);
			gx += 0.25 * qx;
			gz += 0.25 * qz;
			glen += 0.25 * Math::sqrt(qx * qx + qz * qz);
		}
	}
	// Remapped so an even slope (and a gently curved one) keeps the full effect.
	const double coherence = glen > 1e-9 ? (Math::sqrt(gx * gx + gz * gz) / glen - 0.3) / 0.6 : 0.0;
	TerrainErosionFilter::Params ep;
	ep.seed = uint32_t(seed) * 0x2545F491u + 1u;
	ep.wavelength = detail_wavelength;
	ep.octaves = detail_octaves;
	// An imported map is measured relief: it already holds its gullies and spurs at every wavelength down to its
	// Nyquist limit (two of its pixels, or two grid cells if those are coarser). The filter adds only the octaves
	// finer than that (band-limited amplification), as a DEM super-resolution adds only what the survey could not
	// resolve; its coarser octaves cut a second set of gullies into slopes that had their own, a comb of parallel
	// ribs some 20 m apart on every wall of an imported range.
	const real_t import_band = _import_band();
	while (import_band > 0.0 && ep.octaves > 0 && ep.wavelength >= import_band * 0.999) {
		ep.wavelength *= 0.5;
		ep.octaves--;
	}
	if (ep.octaves <= 0) {
		return base;
	}
	ep.depth = detail_depth;
	ep.detail = detail_reach;
	ep.gully_weight = detail_gully_weight;
	ep.assumed_slope = detail_assumed_slope;
	ep.valley_height = result_min;
	ep.peak_height = MAX(result_max, result_min + 1.0f);
	// Crests: where the gullies fade (low coherence) on convex ground. There the filter's own result would fall to
	// its fade target, raised over the flanks' mean by tens of metres in the few metres round a pointed summit
	// (needle spires on a range's tops): the target fades out with the crest's weight, so a crest meets its flanks,
	// and the ridged noise below gives it its broken line instead.
	// The weight is taken on the grid nodes, from the node heights themselves, and interpolated between them like the
	// heights (Catmull-Rom). Measured at the sample, the stencil's curvature and coherence of the cubic surface swing
	// with the sample's place in its cell, and the fade target (tens of metres) followed them into a comb of teeth
	// along every crest; linear between the nodes it kinked at each one. Each node takes the largest weight of the
	// nodes round it, so a summit standing between nodes still has its full weight on all four.
	double w = 0.0;
	double rock = 0.0; // the crest's rocky share (_crest_raw): pinnacles only on rocky crests
	{
		const real_t fgx = CLAMP((p_x - rect.position.x) / e, real_t(0.0), real_t(nx - 1));
		const real_t fgz = CLAMP((p_z - rect.position.y) / e, real_t(0.0), real_t(ny - 1));
		const int ix = MIN(int(Math::floor(fgx)), nx - 2);
		const int iz = MIN(int(Math::floor(fgz)), ny - 2);
		const double tx = double(fgx) - ix;
		const double tz = double(fgz) - iz;
		auto cr = [](double p0, double p1, double p2, double p3, double t) -> double {
			return p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
		};
		// The baked grid when the ground is final, else the same weights from the heights.
		// Read once: a touch-up on the main thread marks the grid stale while readers on other threads (streamed
		// plants, rocks, the landscape) are mid-way; the storage stays allocated (_bake_crest_weight writes in place),
		// so a pointer taken here stays valid. Indexing the vector after a clear() crashed (#437).
		const bool baked = crest_baked.load(std::memory_order_acquire) && crest_weight.size() == heights.size() && crest_rock.size() == heights.size();
		const float *cw_p = baked ? crest_weight.ptr() : nullptr;
		const float *cr_p = baked ? crest_rock.ptr() : nullptr;
		double rows[4], rows_rock[4];
		for (int j = 0; j < 4; j++) {
			const int z = CLAMP(iz - 1 + j, 0, ny - 1);
			double d[4], dr[4];
			for (int i = 0; i < 4; i++) {
				const int x = CLAMP(ix - 1 + i, 0, nx - 1);
				if (baked) {
					d[i] = double(cw_p[z * nx + x]);
					dr[i] = double(cr_p[z * nx + x]);
				} else {
					double r = 0.0;
					d[i] = double(float(_crest_node(x, z, &r)));
					dr[i] = double(float(r));
				}
			}
			rows[j] = cr(d[0], d[1], d[2], d[3], tx);
			rows_rock[j] = cr(dr[0], dr[1], dr[2], dr[3], tx);
		}
		w = CLAMP(cr(rows[0], rows[1], rows[2], rows[3], tz), 0.0, 1.0);
		rock = CLAMP(cr(rows_rock[0], rows_rock[1], rows_rock[2], rows_rock[3], tz), 0.0, 1.0);
	}
	ep.fade_scale = 1.0 - w;
	double off = TerrainErosionFilter::offset(ep, p_x, p_z, base, gx, gz, coherence);
	// An irregular ridged noise on the crests, so a crest line keeps pinnacles and cols of varied size instead of
	// turning straight (or a regular comb).
	if (detail_crest > 0.0) {
		if (w > 0.0 && rock > 0.0) {
			// Only on rocky crests: a soil-mantled ridge stays rounded (a low foreground ridge grew a row of 15 m
			// cones). Scaled by the crest's rocky share, from its flanks' steepness (_crest_raw).
			const double amp = rock * double(detail_crest) * 2.0 * detail_depth / MAX(double(detail_gully_weight), 1e-3) * ep.wavelength;
			// No octave finer than 8 m: a pinnacle a few metres across is all a 1 m grid holds (finer ones drew
			// one-sample spikes along the crests).
			const int crest_oct = MAX(1, MIN(MAX(ep.octaves, 1) + 2, 1 + int(Math::floor(TerrainDMath::log2(MAX(ep.wavelength * 2.0 / 8.0, 1.0))))));
			// About its mean (0.36): the noise is 0.07 to 0.5, so as it was it raised the whole crest band by some
			// 15 m, and on a pointed summit, where that band is the last few metres round the top, the raise stood
			// as a needle spire. Centred, it only breaks the crest line into pinnacles and cols.
			off += w * amp * (TerrainErosionFilter::crest_noise(ep.seed ^ 0x5bd1e995u, p_x, p_z, ep.wavelength * 2.0, crest_oct) - 0.36);
		}
	}
	// Not under water (the seabed and lake beds stay smooth), and never down to the outlets: land the filter cuts
	// stays above the sea (by 0.15 m), so the coast keeps its shape and no hollow floods.
	off *= _water_fade(p_x, p_z);
	if (result_deposition && alluvium_reach.size() == heights.size()) {
		// Alluvium the rivers laid down is smooth (an aggrading surface buries gullies): bedrock gullies and crests
		// fade out over its first half metre, so a fan front or a terrace riser stays a soft bank instead of growing
		// rocky knobs. The fade reaches past the thin
		// edge of a deposit (see _alluvium_reach), so a fan toe does not grow a comb of gullies either.
		// Loose fill does not stand steeper than its angle of repose (about 35 degrees): on steeper ground the
		// sample is rock however much sediment the cells around it hold, and keeps its detail.
		const double steep = CLAMP((Math::sqrt(gx * gx + gz * gz) - 0.7) / 0.3, 0.0, 1.0);
		const double sd = CLAMP(double(_sample(alluvium_reach, p_x, p_z)) / ALLUVIUM_FADE, 0.0, 1.0) * (1.0 - steep * steep * (3.0 - 2.0 * steep));
		off *= 1.0 - sd * sd * (3.0 - 2.0 * sd);
	}
	// Scree buries the bedrock: a talus cone is loose debris at its angle of repose, a smooth plane with no bedrock
	// gullies or ledges in it (they drew long parallel stripes across the cones). Both fade over the first half metre
	// of scree, at any slope (cones stand at repose, about 35 degrees, where the alluvium's steep exception would
	// keep them).
	// The scree is the solver's talus (0 to 1) or the walls' shed scree (scree_age), whichever is more.
	double scree_keep = 1.0;
	double sd = talus.size() == heights.size() ? CLAMP(double(_sample(talus, p_x, p_z)), 0.0, 1.0) : 0.0;
	if (scree_cover.size() == heights.size()) {
		sd = MAX(sd, CLAMP(double(_sample(scree_cover, p_x, p_z)) / 0.5, 0.0, 1.0));
	}
	if (sd > 0.0) {
		scree_keep = 1.0 - sd * sd * (3.0 - 2.0 * sd);
		off *= scree_keep;
	}
	if (has_sea) {
		// Beaches and the coastal strip stay smooth: the detail grows in over the first metres above the sea.
		const double t = CLAMP((double(base) - double(result_min) - 0.5) / 5.5, 0.0, 1.0);
		off *= t * t * (3.0 - 2.0 * t);
	}
	// Ledges on cliffs (row 11 of the waterfall gap list): steep faces of bedded rock weather into steps, each harder
	// bed a ledge over a softer recess (differential erosion of interbedded strata, Forte et al. 2016; the layered
	// subsurface of Cordonnier et al. 2018, "Sculpting mountains"). Beds about every cliff_ledge_spacing metres, their
	// heights wandering by most of a bed over a few hundred metres; each bed is a bench at its foot and a riser above,
	// faded in from 40 to 55 degrees so soil slopes stay as they were.
	if (cliff_ledge_spacing > 0.0) {
		const double slope = Math::sqrt(gx * gx + gz * gz);
		const double tw = CLAMP((slope - 0.84) / (1.43 - 0.84), 0.0, 1.0);
		double w = tw * tw * (3.0 - 2.0 * tw) * double(cliff_ledge_strength) * _water_fade(p_x, p_z) * scree_keep;
		if (w > 0.0) {
			const double L = double(cliff_ledge_spacing);
			const uint32_t ls = uint32_t(seed) * 0x9E3779B1u + 77u;
			const double wob = L * (0.8 * _gen_value_noise(ls, p_x, p_z, 240.0) + 0.25 * _gen_value_noise(ls + 1u, p_x, p_z, 60.0));
			// Caprock armour: a cliff of bedded rock retreats as a whole, its hard beds shielding the softer ones below,
			// so its benches run level along the strike for tens to hundreds of metres and gullies notch it only here
			// and there (Ward, Anderson and Haff 2011, "Numerical modeling of cliff and talus" in layered rock; the
			// caprock-and-ledge walls of plateau country). The bedrock gullies of the detail filter fade on the ledged
			// faces by cliff_ledge_armour (wandering over 300 m, so some faces keep more of them), so the beds' contours,
			// and with them the benches and their lips, run long and straight instead of bending into every gully.
			if (cliff_ledge_armour > 0.0) {
				off *= 1.0 - double(cliff_ledge_armour) * w * CLAMP(0.6 + 0.6 * _gen_value_noise(ls + 5u, p_x, p_z, 300.0), 0.0, 1.0);
			}
			const double h0 = double(base) + off;
			// Beds of uneven thickness: the bed count runs on a monotonic warp of height (two incommensurate waves,
			// slope stays positive), and each bed's ledge share is its own.
			const double hw = (h0 + wob) / L;
			const double q = hw + 0.22 * TerrainDMath::sin(hw * 2.3999632) + 0.12 * TerrainDMath::sin(hw * 0.9213 + 1.7);
			// Bed boundaries in bed units: each unit holds none (a quarter of them), one or two (three in ten) at a
			// random place, so bed thickness runs from a tenth of the spacing to near three times it with no rhythm,
			// as bed thicknesses in a stratal column do (log-normal to exponential frequencies; Drummond and
			// Wilkinson 1996, "Stratal thickness frequencies and the prevalence of orderedness in stratigraphic
			// sequences"). Beds are harder or softer: a soft bed weathers back as a plain slope with no ledge.
			const int64_t fu = int64_t(Math::floor(q));
			double b0 = double(fu - 3);
			double b1 = double(fu + 4);
			uint32_t b0h = 0u;
			for (int64_t c = fu - 3; c <= fu + 3; c++) {
				const uint32_t ch = uint32_t(_gen_hash01(uint32_t(c) * 0x9E3779B1u ^ ls, 0x27d4eb2fu) * 4294967295.0);
				const double u0 = double(ch & 0xFFFFu) / 65535.0;
				const int n = u0 < 0.25 ? 0 : (u0 < 0.7 ? 1 : 2);
				for (int k = 0; k < n; k++) {
					const uint32_t kh = uint32_t(_gen_hash01(ch, uint32_t(k) + 11u) * 4294967295.0);
					const double bp = double(c) + (double(k) + 0.1 + 0.8 * double(kh & 0xFFFFu) / 65535.0) / double(n);
					if (bp <= q && bp > b0) {
						b0 = bp;
						b0h = kh;
					} else if (bp > q && bp < b1) {
						b1 = bp;
					}
				}
			}
			const double f = (q - b0) / MAX(b1 - b0, 1e-6);
			// Each bed: a narrow bench (20 to 35 percent of the bed, rising a quarter of its height, so it still sheds
			// water and scree; rising a tenth, every bench held snow and the face read as regular white stripes) and the
			// riser above it; how much of that step a bed holds is its hardness (none for a
			// fifth of them), which also wanders along the face over a couple of hundred metres (beds pinch out).
			const double l = 0.2 + 0.15 * double((b0h >> 8) & 0xFFFF) / 65535.0;
			const double hard_u = double(b0h >> 24) / 255.0;
			double hard = CLAMP((hard_u - 0.2) / 0.3, 0.0, 1.0);
			hard *= CLAMP(0.75 + 0.5 * _gen_value_noise(ls + 2u + uint32_t(b0h & 0xFFu), p_x, p_z, 180.0), 0.0, 1.0);
			const double step = f < l ? 0.25 * f / l : 0.25 + 0.75 * (f - l) / (1.0 - l);
			const double t = b0 + (b1 - b0) * (f + (step - f) * hard);
			// Back from bed units to height: invert the warp locally (Newton step from q).
			const double qt = t;
			const double dq = 1.0 + 0.22 * 2.3999632 * TerrainDMath::cos(hw * 2.3999632) + 0.12 * 0.9213 * TerrainDMath::cos(hw * 0.9213 + 1.7);
			const double ht = (hw + (qt - q) / dq) * L - wob;
			off += w * (ht - h0);
			if (r_ledge) {
				r_ledge->valid = true;
				r_ledge->q = q;
				r_ledge->b0 = b0;
				r_ledge->b1 = b1;
				r_ledge->spacing = L;
				r_ledge->hard = hard;
				r_ledge->weight = w;
				r_ledge->gx = gx;
				r_ledge->gz = gz;
			}
		}
	}
	// With a sea, a cut deeper than a quarter of the ground's height above that floor is compressed smoothly (exponentially, same
	// slope where it starts) to at most half of it, so gully floors near the coast keep sloping down to the sea
	// instead of flattening on it; high ground keeps its full detail.
	const double floor_h = double(result_min) + (has_sea ? 0.15 : 0.0);
	const double room = double(base) - floor_h;
	if (has_sea && off < -0.25 * room && room > 0.0) {
		const double q = 0.25 * room;
		off = -(q + q * (1.0 - TerrainDMath::exp((off + q) / q)));
	}
	return float(MAX(double(base) + off, MIN(double(base), floor_h)));
}

TerrainGenerator3D::LedgeProbe TerrainGenerator3D::_ledge_probe(real_t p_x, real_t p_z) const {
	LedgeProbe pr;
	_ground_detail(p_x, p_z, &pr);
	return pr;
}

// Ledge lips (docs/ideas/terrain-generation.md, "Ledge lips"). A bench's outer edge is where the bed coordinate q
// crosses a bed's lower boundary: found on a grid p_step apart (each node's edge along its steeper axis, so a lip is
// met once per row), then by bisection on q. The cap a slab can make there is bounded as a cantilever: a beam of
// thickness t breaks in bending at an overhang of sqrt(sigma_t t / (3 rho g)) (Young and Young 1992, "Sandstone
// Landforms"; tensile strength of weathered sedimentary rock about 1 MPa, rho g 25 kN/m3), and the joints cut it into
// blocks a couple of metres long, so it stands out no more than 1.2 m and no more than one and a half times its
// thickness, scaled by the bed's hardness.
void TerrainGenerator3D::get_ledge_lips(const Rect2 &p_rect, real_t p_step, LocalVector<LedgeLip> &r_lips) const {
	r_lips.clear();
	if (cliff_ledge_spacing <= 0.0 || heights.is_empty() || p_step <= 0.0) {
		return;
	}
	const Rect2 r = p_rect.intersection(get_result_rect());
	if (!r.has_area()) {
		return;
	}
	const int gx_n = MIN(int(Math::ceil(r.size.x / p_step)) + 1, 4096);
	const int gz_n = MIN(int(Math::ceil(r.size.y / p_step)) + 1, 4096);
	LocalVector<LedgeProbe> grid;
	grid.resize(uint32_t(gx_n * gz_n));
	for (int j = 0; j < gz_n; j++) {
		for (int i = 0; i < gx_n; i++) {
			grid[j * gx_n + i] = _ledge_probe(r.position.x + i * p_step, r.position.y + j * p_step);
		}
	}
	const Rect2 rr = get_result_rect();
	auto h_at = [&](real_t p_x, real_t p_z) {
		return real_t(_ground(CLAMP(p_x, rr.position.x, rr.get_end().x), CLAMP(p_z, rr.position.y, rr.get_end().y)));
	};
	for (int j = 0; j < gz_n; j++) {
		for (int i = 0; i < gx_n; i++) {
			const LedgeProbe &a = grid[j * gx_n + i];
			if (!a.valid) {
				continue;
			}
			const bool along_x = Math::abs(a.gx) >= Math::abs(a.gz);
			const int i2 = along_x ? i + 1 : i, j2 = along_x ? j : j + 1;
			if (i2 >= gx_n || j2 >= gz_n) {
				continue;
			}
			const LedgeProbe &c = grid[j2 * gx_n + i2];
			if (!c.valid) {
				continue;
			}
			const LedgeProbe *lo = a.q <= c.q ? &a : &c;
			const LedgeProbe *hi = a.q <= c.q ? &c : &a;
			const double B = hi->b0;
			if (!(lo->q < B && hi->q >= B)) {
				continue;
			}
			// Bisection on q from the low point to the high point.
			Vector2 p_lo(r.position.x + i * p_step, r.position.y + j * p_step);
			Vector2 p_hi(r.position.x + i2 * p_step, r.position.y + j2 * p_step);
			if (lo != &a) {
				SWAP(p_lo, p_hi);
			}
			LedgeProbe up = *hi, dn = *lo;
			for (int it = 0; it < 10; it++) {
				const Vector2 m = (p_lo + p_hi) * 0.5;
				const LedgeProbe pm = _ledge_probe(m.x, m.y);
				if (!pm.valid) {
					break;
				}
				if (pm.q < B) {
					p_lo = m;
					dn = pm;
				} else {
					p_hi = m;
					up = pm;
				}
			}
			const double g = Math::sqrt(up.gx * up.gx + up.gz * up.gz);
			// Only where the bench is drawn: the ledges' weight (steep enough, not under water or scree) and the bed's
			// hardness both hold most of the step.
			if (g < 1e-4 || up.weight < 0.25 || up.weight * up.hard < 0.15) {
				continue;
			}
			LedgeLip lip;
			// Out across the bed's own contour, the gradient of q at the lip: a bed boundary is level, so along it the
			// lip neither rises nor falls. The surface's smoothed slope (up.gx, up.gz) misses the gullies the lip
			// bends round, and a tangent across it ran down their sides (half the lips of a world fell a metre per metre
			// along their tangent).
			{
				const real_t e = 0.5;
				const LedgeProbe px0 = _ledge_probe(p_hi.x - e, p_hi.y), px1 = _ledge_probe(p_hi.x + e, p_hi.y);
				const LedgeProbe pz0 = _ledge_probe(p_hi.x, p_hi.y - e), pz1 = _ledge_probe(p_hi.x, p_hi.y + e);
				const double qx = px1.valid && px0.valid ? px1.q - px0.q : 0.0;
				const double qz = pz1.valid && pz0.valid ? pz1.q - pz0.q : 0.0;
				const double ql = Math::sqrt(qx * qx + qz * qz);
				lip.out = ql > 1e-9 ? Vector3(real_t(-qx / ql), 0, real_t(-qz / ql)) : Vector3(real_t(-up.gx / g), 0, real_t(-up.gz / g));
			}
			lip.position = Vector3(p_hi.x, h_at(p_hi.x, p_hi.y), p_hi.y);
			lip.bed_thickness = float(MAX(B - dn.b0, 0.05) * up.spacing);
			lip.cap_thickness = CLAMP(0.3f * lip.bed_thickness, 0.3f, 1.5f);
			lip.hardness = float(up.hard);
			lip.weight = float(up.weight);
			const float cant = Math::sqrt(1.0e6f * lip.cap_thickness / (3.0f * 25000.0f));
			lip.overhang = lip.hardness * MIN(cant, MIN(1.2f, 1.5f * lip.cap_thickness));
			// A real break in slope only: the bench over the first metre in flatter than the riser over the first metre
			// out (where the bed's own bench is steep, or the tile erosion cut across it, there is no lip to cap).
			{
				const real_t in_y = h_at(lip.position.x - lip.out.x, lip.position.z - lip.out.z) - lip.position.y;
				const real_t out_y = lip.position.y - h_at(lip.position.x + lip.out.x, lip.position.z + lip.out.z);
				if (!(in_y < 0.8 * out_y)) {
					continue;
				}
			}
			// The riser's normal halfway down the bed under the lip.
			const real_t d = real_t(0.5 * lip.bed_thickness / g);
			const Vector3 q = lip.position + lip.out * d;
			const real_t e = 0.5;
			const real_t hx = h_at(q.x + e, q.z) - h_at(q.x - e, q.z);
			const real_t hz = h_at(q.x, q.z + e) - h_at(q.x, q.z - e);
			lip.face_normal = Vector3(-hx, 2.0 * e, -hz).normalized();
			r_lips.push_back(lip);
		}
	}
}

TypedArray<Dictionary> TerrainGenerator3D::get_ledge_lips_bind(const Rect2 &p_rect, real_t p_step) const {
	LocalVector<LedgeLip> lips;
	get_ledge_lips(p_rect, p_step, lips);
	TypedArray<Dictionary> out;
	for (const LedgeLip &l : lips) {
		Dictionary d;
		d["position"] = l.position;
		d["out"] = l.out;
		d["face_normal"] = l.face_normal;
		d["bed_thickness"] = l.bed_thickness;
		d["cap_thickness"] = l.cap_thickness;
		d["overhang"] = l.overhang;
		d["hardness"] = l.hardness;
		d["weight"] = l.weight;
		out.push_back(d);
	}
	return out;
}

float TerrainGenerator3D::SculptFine::at(real_t p_x, real_t p_z) const {
	if (image.is_null() || !rect.has_point(Vector2(p_x, p_z))) {
		return 0.0f;
	}
	const int w = image->get_width();
	const int h = image->get_height();
	const float fx = float((p_x - rect.position.x) / rect.size.x) * w - 0.5f;
	const float fz = float((p_z - rect.position.y) / rect.size.y) * h - 0.5f;
	const int x0 = CLAMP(int(Math::floor(fx)), 0, w - 1);
	const int z0 = CLAMP(int(Math::floor(fz)), 0, h - 1);
	const int x1 = MIN(x0 + 1, w - 1);
	const int z1 = MIN(z0 + 1, h - 1);
	const float ax = CLAMP(fx - Math::floor(fx), 0.0f, 1.0f);
	const float az = CLAMP(fz - Math::floor(fz), 0.0f, 1.0f);
	const float *d = reinterpret_cast<const float *>(image->ptr());
	return Math::lerp(Math::lerp(d[z0 * w + x0], d[z0 * w + x1], ax), Math::lerp(d[z1 * w + x0], d[z1 * w + x1], ax), az) * scale;
}

// The ground at (x, z): a nest's inside its rect, blended into this world's own over the nest's relaxation band.
float TerrainGenerator3D::_ground(real_t p_x, real_t p_z, real_t p_belt) const {
	for (const TerrainGenerator3D *nest : nest_list) {
		const Rect2 &r = nest->result_rect;
		const real_t d = MIN(MIN(p_x - r.position.x, r.position.x + r.size.x - p_x), MIN(p_z - r.position.y, r.position.y + r.size.y - p_z));
		if (d < 0.0) {
			continue;
		}
		const real_t w = nest->nest_w_world;
		const float g_nest = nest->_ground(p_x, p_z);
		if (d >= w || Math::is_nan(g_nest)) {
			return Math::is_nan(g_nest) ? _ground_own(p_x, p_z, p_belt) : g_nest;
		}
		const float t = float(Math::smoothstep(real_t(0.0), w, d));
		return Math::lerp(_ground_own(p_x, p_z, p_belt), g_nest, t);
	}
	return _ground_own(p_x, p_z, p_belt);
}

float TerrainGenerator3D::_ground_own(real_t p_x, real_t p_z, real_t p_belt) const {
	float g = _ground_detail(p_x, p_z);
	if (Math::is_nan(g)) {
		return g;
	}
	if (!sculpt_fine.is_empty() && sculpt_nodes.size() == uint32_t(nx * ny)) {
		// Sculpt layers: the strokes finer than the grid (their sum less what the nodes already carry).
		float fine = -_sample(sculpt_nodes, p_x, p_z);
		for (const SculptFine &f : sculpt_fine) {
			fine += f.at(p_x, p_z);
		}
		g += fine;
	}
	// A flatten touch-up keeps its ground flat: the erosion detail fades under it.
	if (!touch_flat.is_empty()) {
		const float f = CLAMP(_sample(touch_flat, p_x, p_z), 0.0f, 1.0f);
		if (f > 0.0f) {
			const float base = _ground_base(p_x, p_z);
			g = base + (g - base) * (1.0f - f);
		}
	}
	if (tile_erosion_enabled && _tile_on() && !_droplets_skipped()) {
		// The tile erosion's gullies belong to the ground before the touch-ups: they fade where a brush moved it.
		const float keep = touch_mask.is_empty() ? 1.0f : 1.0f - CLAMP(_sample(touch_mask, p_x, p_z), 0.0f, 1.0f);
		// The droplets ran on the tile grid (tile_cell, 2 m) over the detailed ground sampled at its nodes; the
		// detail between the nodes (gullies a few metres across, the erosion filter's finer octaves) is the residual
		// against the nodes' bilinear surface. Where the droplets laid sediment down it buries that residual: an
		// aggrading surface is smooth (as the alluvium fade in _ground_detail). Added back in full, a filled gully's
		// sub-grid V came back as a step up to a metre high wherever its floor fell between two nodes (the eroded
		// surface is the bilinear nodes plus the residual, and a kink in one met a kink off the node in the other).
		const float td = _tile_sample(TILE_DELTA, p_x, p_z);
		float bury = 0.0f;
		if (td > 0.0f) {
			bury = float(Math::smoothstep(0.1, 0.6, double(td)));
		}
		const float residual = bury > 0.0f ? g - _tile_sample(TILE_INPUT, p_x, p_z) : 0.0f;
		float tiles = td - residual * bury - _gully_cut(p_x, p_z);
		// On a river's working belt (_channel_corridor) the river reworks its floor, so neither the tiles' gullies beside
		// its course nor their load along it stand there: only their mean over the belt does (how far they lowered or
		// raised the valley floor as a whole), averaged over a disc of half the belt's inner width. With the whole
		// change taken out the belt stood metres proud of the eroded valley round it, a step at its edge and the river
		// in a trench below the floor.
		// p_belt > 0: the ground as a belt of that disc radius will leave it, for the cut that lays the belt
		// (_cut_river_channels): its bed set on the tiles' relief before the belt smoothed it lay up to a metre over
		// the floor the belt then left, the water under the ground.
		real_t radius = p_belt;
		float w = p_belt > 0.0f ? 1.0f : 0.0f;
		if (w < 1.0f && !chan_buckets.is_empty()) {
			w = _channel_corridor(p_x, p_z, &radius);
		}
		if (w > 0.0f && radius > 0.0f) {
			// A Gaussian over a Vogel (golden angle) disc of 24 taps: rings of a few taps alias the gullies' rows into
			// stripes across the belt.
			float sum = 0.0f, wsum = 0.0f;
			for (int i = 0; i < 24; i++) {
				const real_t t = Math::sqrt((real_t(i) + 0.5f) / 24.0f);
				const real_t ang = real_t(i) * real_t(2.39996323);
				const float wt = float(Math::exp(-2.0f * t * t));
				sum += wt * _tile_sample(TILE_DELTA, p_x + radius * t * Math::cos(ang), p_z + radius * t * Math::sin(ang));
				wsum += wt;
			}
			tiles = Math::lerp(tiles, sum / wsum, w);
		}
		g += tiles * _water_fade(p_x, p_z) * keep;
		if (has_sea) {
			g = MAX(g, MIN(_ground_base(p_x, p_z), result_min + 0.15f));
		}
	}
	if (!chan_buckets.is_empty()) {
		g = _apply_channels(p_x, p_z, g);
	}
	// Around a lake the detail and the tile erosion may not take ground that was above the water below it: the
	// shore and the dam hold the lake, and its surface ends where they rise.
	if (!lake_rim.is_empty()) {
		const int x = CLAMP(int(Math::round((p_x - result_rect.position.x) / result_cell)), 0, nx - 1);
		const int z = CLAMP(int(Math::round((p_z - result_rect.position.y) / result_cell)), 0, ny - 1);
		const float level = lake_rim[z * nx + x];
		if (!Math::is_nan(level)) {
			// Full within a cell of the water, fading out over the next two (a hard edge at the ring left terraces with
			// stepped walls along the cell lines).
			const float w = CLAMP(_sample(lake_rim_weight, p_x, p_z), 0.0f, 1.0f);
			const float hold = MIN(_ground_base(p_x, p_z), level + 0.05f);
			if (g < hold) {
				g = Math::lerp(g, hold, w);
			}
		}
	}
	g = lip_buckets.is_empty() ? g : _apply_lips(p_x, p_z, g);
	if (!dune_sand.is_empty()) {
		g += _dune_sample(dune_sand, p_x, p_z);
	}
	if (!sea_sand.is_empty()) {
		// The sand buries the ground's detail and gullies: it settles on the simulated ground the sea was grown on,
		// not on the noise added after, which would print through as lumps a few metres high all over the stoss.
		// Nebkhas sit on that surface (they are too small to fill a gully).
		const float sand = _sea_sample(p_x, p_z);
		if (sand > 0.0f) {
			const float bury = float(Math::smoothstep(0.2, 2.0, double(sand)));
			const float base = _ground_base(p_x, p_z);
			g = g + (base - g) * bury;
			g += sand;
		}
		g += _nebkha_sample(p_x, p_z);
		if (!oases.is_empty()) {
			g = _oasis_height(p_x, p_z, g);
		}
	}
	if (!lobe_buckets.is_empty()) {
		g += _lobe_sample(p_x, p_z).x;
	}
	return g;
}

void TerrainGenerator3D::_bucket_channels() {
	chan_buckets.clear();
	if (channels.is_empty()) {
		return;
	}
	const Vector2 world0 = result_rect.position;
	{
		chan_bx = int(Math::ceil(result_rect.size.x / CHANNEL_BUCKET)) + 1;
		chan_bz = int(Math::ceil(result_rect.size.y / CHANNEL_BUCKET)) + 1;
		chan_buckets.resize(chan_bx * chan_bz);
		for (uint32_t ci = 0; ci < channels.size(); ci++) {
			const Channel &ch = channels[ci];
			Rect2 box(ch.points[0], Vector2());
			for (const Vector2 &q : ch.points) {
				box.expand_to(q);
			}
			box = box.grow(MAX(2.0f * ch.half_width + ch.bank_max, CHANNEL_CORRIDOR_OUT * ch.half_width + 2.0f * ch.belt_max) + 1.0f);
			const int x0 = CLAMP(int(Math::floor((box.position.x - world0.x) / CHANNEL_BUCKET)), 0, chan_bx - 1);
			const int x1 = CLAMP(int(Math::floor((box.get_end().x - world0.x) / CHANNEL_BUCKET)), 0, chan_bx - 1);
			const int z0 = CLAMP(int(Math::floor((box.position.y - world0.y) / CHANNEL_BUCKET)), 0, chan_bz - 1);
			const int z1 = CLAMP(int(Math::floor((box.get_end().y - world0.y) / CHANNEL_BUCKET)), 0, chan_bz - 1);
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					const real_t bx0 = world0.x + x * CHANNEL_BUCKET, bz0 = world0.y + z * CHANNEL_BUCKET;
					const Rect2 cell(bx0, bz0, CHANNEL_BUCKET, CHANNEL_BUCKET);
					bool near = false;
					for (uint32_t k = 0; k < ch.points.size() && !near; k++) {
						near = cell.grow(MAX(2.0f * ch.half_width + ch.bank_max, CHANNEL_CORRIDOR_OUT * ch.half_width + 2.0f * ch.belt_max) + 1.0f).has_point(ch.points[k]);
					}
					if (near) {
						chan_buckets[z * chan_bx + x].push_back(int(ci));
					}
				}
			}
		}
	}
}

// The share of a river's working corridor at a point: 1 within two bankfull widths of a channel's bank (CHANNEL_CORRIDOR_IN
// half widths from its centre), none past CHANNEL_CORRIDOR_OUT. The droplet tiles ran before the rivers were cut and
// know nothing of the channels: along the routed course they wore gullies beside the low line the cut follows and laid
// their load down between, and those stood as a ridge of mounds a metre or two high beside the channel, parallel to it. A river
// reworks the floor of its own belt (a meander belt is some 1.5 to 2 bankfull widths to each side: Leopold and Wolman
// 1960; Williams 1986), so the tiles' relief does not stand there. A meandered reach (_river_planform) left the low line
// the tiles wore: its belt is the band the bends sweep, the meander's amplitude each side of that line (Channel.meander,
// Channel.belt_amp) and the same margin past it, so the load along the old line goes too.
float TerrainGenerator3D::_channel_corridor(real_t p_x, real_t p_z, real_t *r_radius) const {
	const int bx = int(Math::floor((p_x - result_rect.position.x) / CHANNEL_BUCKET));
	const int bz = int(Math::floor((p_z - result_rect.position.y) / CHANNEL_BUCKET));
	if (chan_buckets.is_empty() || bx < 0 || bz < 0 || bx >= chan_bx || bz >= chan_bz) {
		return 0.0f;
	}
	const Vector2 pp(p_x, p_z);
	float w = 0.0f;
	for (int ci : chan_buckets[bz * chan_bx + bx]) {
		const Channel &ch = channels[ci];
		if (!ch.braid.is_empty() || ch.half_width <= 0.0f) {
			continue;
		}
		const bool belt = ch.meander.size() == ch.points.size() && ch.belt_amp.size() == ch.points.size();
		const real_t in = CHANNEL_CORRIDOR_IN * ch.half_width, out = CHANNEL_CORRIDOR_OUT * ch.half_width;
		real_t best = 1e30f;
		real_t best_axis = 1e30f; // distance to the old low line less the meander's amplitude there
		for (uint32_t k = 1; k < ch.points.size(); k++) {
			const Vector2 a = ch.points[k - 1], ab = ch.points[k] - a;
			const real_t t = CLAMP((pp - a).dot(ab) / MAX(ab.length_squared(), real_t(1e-6)), real_t(0.0), real_t(1.0));
			best = MIN(best, pp.distance_to(a + ab * t));
			if (belt) {
				const Vector2 c = a - ch.meander[k - 1], cd = (ch.points[k] - ch.meander[k]) - c;
				const real_t u = CLAMP((pp - c).dot(cd) / MAX(cd.length_squared(), real_t(1e-6)), real_t(0.0), real_t(1.0));
				const real_t amp = Math::lerp(ch.belt_amp[k - 1], ch.belt_amp[k], u);
				best_axis = MIN(best_axis, pp.distance_to(c + cd * u) - amp);
			}
		}
		best = MIN(best, best_axis);
		if (best < out) {
			const float wc = 1.0f - float(Math::smoothstep(double(in), double(out), double(best)));
			if (wc > w) {
				w = wc;
				if (r_radius) {
					*r_radius = 0.5f * in;
				}
			}
		}
	}
	return w;
}

// The meandered channels at full resolution: a parabolic bed within the half width, its banks easing back to the
// ground over a half width more. Only lowers the ground.
float TerrainGenerator3D::_apply_channels(real_t p_x, real_t p_z, float p_g) const {
	const int bx = int(Math::floor((p_x - result_rect.position.x) / CHANNEL_BUCKET));
	const int bz = int(Math::floor((p_z - result_rect.position.y) / CHANNEL_BUCKET));
	if (bx < 0 || bz < 0 || bx >= chan_bx || bz >= chan_bz) {
		return p_g;
	}
	float g = p_g;
	const Vector2 pp(p_x, p_z);
	for (int ci : chan_buckets[bz * chan_bx + bx]) {
		const Channel &ch = channels[ci];
		if (!ch.braid.is_empty()) {
			// A braidplain: the nearest row along it and the signed offset across, its relief bilinear.
			real_t bd = 1e30f, off = 0.0, row = 0.0;
			for (uint32_t k = 1; k < ch.points.size(); k++) {
				const Vector2 a = ch.points[k - 1], b = ch.points[k];
				const Vector2 ab = b - a;
				const real_t l2 = MAX(ab.length_squared(), real_t(1e-6));
				const real_t t = CLAMP((pp - a).dot(ab) / l2, real_t(0.0), real_t(1.0));
				const Vector2 q = pp - (a + ab * t);
				const real_t dd = q.length_squared();
				if (dd < bd) {
					bd = dd;
					row = real_t(k - 1) + t;
					off = (ab.x * q.y - ab.y * q.x) / Math::sqrt(l2);
				}
			}
			if (off <= -ch.braid_half || off >= ch.braid_half) {
				continue;
			}
			const int C = ch.braid_cols;
			const int R = int(ch.points.size());
			const real_t fc = (off + ch.braid_half) / (2.0f * ch.braid_half) * real_t(C - 1);
			const int c0 = CLAMP(int(fc), 0, C - 2), r0 = CLAMP(int(row), 0, R - 2);
			const real_t tc = CLAMP(fc - c0, real_t(0.0), real_t(1.0)), tr = CLAMP(row - r0, real_t(0.0), real_t(1.0));
			const float v = Math::lerp(Math::lerp(ch.braid[r0 * C + c0], ch.braid[r0 * C + c0 + 1], float(tc)), Math::lerp(ch.braid[(r0 + 1) * C + c0], ch.braid[(r0 + 1) * C + c0 + 1], float(tc)), float(tr));
			g += v;
			continue;
		}
		g = _channel_target(ch, pp, g);
	}
	return g;
}

// One plain channel's cut at a point: a parabolic bed within the half width, the banks easing back to the ground.
float TerrainGenerator3D::_channel_target(const Channel &p_ch, const Vector2 &p_at, float p_g) {
	real_t best = 1e30f, bed = 0.0, dep = 0.0, bank = 0.0, bend = 0.0, side = 0.0;
	const bool banks = p_ch.bank.size() == p_ch.points.size();
	const bool bends = p_ch.bend.size() == p_ch.points.size();
	for (uint32_t k = 1; k < p_ch.points.size(); k++) {
		const Vector2 a = p_ch.points[k - 1], b = p_ch.points[k];
		const Vector2 ab = b - a;
		const real_t l2 = MAX(ab.length_squared(), real_t(1e-6));
		const real_t t = CLAMP((p_at - a).dot(ab) / l2, real_t(0.0), real_t(1.0));
		const real_t dd = p_at.distance_to(a + ab * t);
		if (dd < best) {
			best = dd;
			real_t tb = t;
			if (k < p_ch.fall.size() && p_ch.fall[k]) {
				// A fall: level to the lip, then the face over its last FALL_FACE metres.
				const real_t len = Math::sqrt(l2);
				const real_t face = MIN(real_t(FALL_FACE), len);
				tb = CLAMP((t * len - (len - face)) / face, real_t(0.0), real_t(1.0));
			}
			bed = Math::lerp(p_ch.bed[k - 1], p_ch.bed[k], tb);
			dep = Math::lerp(p_ch.dep[k - 1], p_ch.dep[k], t);
			bank = banks ? Math::lerp(p_ch.bank[k - 1], p_ch.bank[k], t) : real_t(0.0);
			bend = bends ? Math::lerp(p_ch.bend[k - 1], p_ch.bend[k], t) : real_t(0.0);
			const Vector2 ap = p_at - a;
			side = ab.x * ap.y - ab.y * ap.x >= 0.0f ? real_t(1.0) : real_t(-1.0); // + on the side a positive bend turns to
		}
	}
	const real_t hw = p_ch.half_width;
	// In a bend the bed tilts across the channel (Engelund 1974; Johannesson and Parker 1989): the depth h(n) =
	// H (1 + A n / R), n toward the outer bank, so the pool lies under the outer bank and the bed rises to a bar on the
	// inner one (Dietrich 1987), the cross section's area kept (the tilt is odd across it). Channel.bend holds a =
	// A (W / 2) / R. The outer bank steepens to a cut bank, the inner one eases out as the point bar, its slope the
	// bed's tilt run on.
	const real_t a = bend;
	const bool inner = side * a > 0.0f;
	const real_t run = MAX(hw, bank) * (inner ? 1.0f + Math::abs(a) : 1.0f - 0.5f * Math::abs(a));
	const real_t reach_out = MAX(hw, bank) * (1.0f + Math::abs(a));
	if (best >= hw + reach_out) {
		return p_g;
	}
	const real_t top = bed + dep;
	real_t target;
	if (best <= hw) {
		const real_t u = side * best / hw; // -1 to 1 across, + on the inner side of a positive bend
		target = top - dep * (1.0f - u * u) * (1.0f - a * u);
	} else if (best < hw + run) {
		const real_t t = (best - hw) / run;
		target = Math::lerp(top, real_t(p_g), t * t * (3.0f - 2.0f * t));
	} else {
		return p_g;
	}
	return MIN(p_g, float(target));
}

// Bilinear on the tile erosion grid (its cells are fine: a few metres); on demand, from the block holding the cell
// (one block a thread is kept at hand, so steady reads take no lock).
float TerrainGenerator3D::_tile_sample(int p_channel, real_t p_x, real_t p_z) const {
	if (!_tile_on()) {
		return 0.0f;
	}
	const real_t gx = CLAMP((p_x - result_rect.position.x) / tile_cell, real_t(0.0), real_t(tile_nx - 1));
	const real_t gz = CLAMP((p_z - result_rect.position.y) / tile_cell, real_t(0.0), real_t(tile_nz - 1));
	const int x0 = MIN(int(gx), tile_nx - 2);
	const int z0 = MIN(int(gz), tile_nz - 2);
	const real_t fx = gx - x0;
	const real_t fz = gz - z0;
	if (!tile_lazy) {
		const LocalVector<float> &grid = p_channel == TILE_DELTA ? tile_delta : (p_channel == TILE_FLOW ? tile_flow : (p_channel == TILE_DEPOSIT ? tile_deposit : tile_input));
		const float *g = grid.ptr();
		const real_t a = Math::lerp(real_t(g[z0 * tile_nx + x0]), real_t(g[z0 * tile_nx + x0 + 1]), fx);
		const real_t b = Math::lerp(real_t(g[(z0 + 1) * tile_nx + x0]), real_t(g[(z0 + 1) * tile_nx + x0 + 1]), fx);
		return float(Math::lerp(a, b, fz));
	}
	struct Held {
		const TerrainGenerator3D *gen = nullptr;
		uint32_t id = 0;
		uint32_t block = UINT32_MAX;
		std::shared_ptr<TileSlot> slot;
	};
	static thread_local Held held;
	const int bx = MIN(x0 / tile_core, tile_tiles_x - 1), bz = MIN(z0 / tile_core, tile_tiles_z - 1);
	const uint32_t block = uint32_t(bz * tile_tiles_x + bx);
	if (held.gen != this || held.id != tile_lazy_id || held.block != block) {
		std::shared_ptr<TileSlot> slot = _tile_slot(tile_blocks, block, TILE_POOL_BLOCKS);
		{
			MutexLock bl(slot->lock);
			if (!slot->ready) {
				_tile_block_build(bx, bz, slot->v);
				slot->ready = true;
			}
		}
		held.gen = this;
		held.id = tile_lazy_id;
		held.block = block;
		held.slot = slot;
	}
	const int bw = MIN((bx + 1) * tile_core, tile_nx - 1) - bx * tile_core + 1;
	const int lx = x0 - bx * tile_core, lz = z0 - bz * tile_core;
	const float *g = held.slot->v.ptr() + p_channel;
	const real_t a = Math::lerp(real_t(g[(lz * bw + lx) * 4]), real_t(g[(lz * bw + lx + 1) * 4]), fx);
	const real_t b = Math::lerp(real_t(g[((lz + 1) * bw + lx) * 4]), real_t(g[((lz + 1) * bw + lx + 1) * 4]), fx);
	return float(Math::lerp(a, b, fz));
}

float TerrainGenerator3D::_dune_sample(const LocalVector<float> &p_grid, real_t p_x, real_t p_z) const {
	if (dune_nx < 2 || dune_nz < 2 || p_grid.size() != uint32_t(dune_nx * dune_nz)) {
		return 0.0f;
	}
	const real_t gx = (p_x - dune_origin.x) / dune_grid_cell;
	const real_t gz = (p_z - dune_origin.y) / dune_grid_cell;
	if (gx < 0.0 || gz < 0.0 || gx > real_t(dune_nx - 1) || gz > real_t(dune_nz - 1)) {
		return 0.0f;
	}
	const int x0 = MIN(int(gx), dune_nx - 2);
	const int z0 = MIN(int(gz), dune_nz - 2);
	const real_t fx = gx - x0;
	const real_t fz = gz - z0;
	const float *g = p_grid.ptr();
	const real_t a = Math::lerp(real_t(g[z0 * dune_nx + x0]), real_t(g[z0 * dune_nx + x0 + 1]), fx);
	const real_t b = Math::lerp(real_t(g[(z0 + 1) * dune_nx + x0]), real_t(g[(z0 + 1) * dune_nx + x0 + 1]), fx);
	return float(Math::lerp(a, b, fz));
}

// Coastal dunes: the beaches feed wind-blown sand inland over a belt behind them, on a grid of dune_cell (terrain_dunes.h:
// Werner's slabs as expected amounts, with marram). The grid is cut into tiles with aprons, each run on its own (in
// parallel; the result does not depend on the threads) with the wind blowing up its own beaches on average, turned by
// dune_wind_angle, and blended across the aprons. The sea, lakes and river channels take the sand that lands on them.
// The sand is added to the ground in _ground.
namespace {
constexpr float DUNE_SUMMER_DROP = 0.35f; // m, the summer water table under the mean (Kenfig, see _dune_tile)
} // namespace

struct TerrainGenerator3D::DuneJob {
	const TerrainGenerator3D *gen;
	Vector2 lo; // the grid's first node
	double dc; // cell, m
	int w, h; // the whole grid
	int tiles_x;
	int core, apron; // cells
	float rate; // m of sand a step on the dry beach face
	const float *to_face; // per node of the result, m to the nearest beach face
	const uint8_t *face; // per node of the result
	LocalVector<LocalVector<float>> *results; // per tile: sand, plants interleaved (empty: no beach in reach)
};

void TerrainGenerator3D::_dune_tile(void *p_job, uint32_t p_tile) {
	DuneJob *job = static_cast<DuneJob *>(p_job);
	const TerrainGenerator3D *gen = job->gen;
	const int tx = int(p_tile) % job->tiles_x;
	const int tz = int(p_tile) / job->tiles_x;
	const int x0 = MAX(tx * job->core - job->apron, 0);
	const int z0 = MAX(tz * job->core - job->apron, 0);
	const int x1 = MIN((tx + 1) * job->core + job->apron, job->w - 1);
	const int z1 = MIN((tz + 1) * job->core + job->apron, job->h - 1);
	const int nx = gen->nx, ny = gen->ny;
	const Vector2 rp = gen->result_rect.position;
	const double cs = gen->cell_size;
	// The wind: up the beach faces within the tile and its apron.
	double wx = 0.0, wz = 0.0;
	{
		const int cx0 = CLAMP(int(Math::floor((job->lo.x + x0 * job->dc - rp.x) / cs)), 1, nx - 2);
		const int cx1 = CLAMP(int(Math::ceil((job->lo.x + x1 * job->dc - rp.x) / cs)), 1, nx - 2);
		const int cz0 = CLAMP(int(Math::floor((job->lo.y + z0 * job->dc - rp.y) / cs)), 1, ny - 2);
		const int cz1 = CLAMP(int(Math::ceil((job->lo.y + z1 * job->dc - rp.y) / cs)), 1, ny - 2);
		for (int z = cz0; z <= cz1; z++) {
			for (int x = cx0; x <= cx1; x++) {
				const int i = z * nx + x;
				if (job->face[i]) {
					wx += double(gen->heights[i + 1]) - double(gen->heights[i - 1]);
					wz += double(gen->heights[i + nx]) - double(gen->heights[i - nx]);
				}
			}
		}
	}
	const double wl = Math::sqrt(wx * wx + wz * wz);
	if (wl <= 0.0) {
		return;
	}
	const double turn = Math::deg_to_rad(double(gen->dune_wind_angle));
	const double ux = wx / wl, uz = wz / wl;
	TerrainDunes d;
	d.wind_x = ux * TerrainDMath::cos(turn) - uz * TerrainDMath::sin(turn);
	d.wind_z = ux * TerrainDMath::sin(turn) + uz * TerrainDMath::cos(turn);
	d.w = x1 - x0 + 1;
	d.h = z1 - z0 + 1;
	d.cell = job->dc;
	const int m = d.w * d.h;
	d.base.resize(m);
	d.inside.assign(m, 0);
	d.water.assign(m, 0);
	d.supply.assign(m, 0.0f);
	d.plant_ok.assign(m, 0.0f);
	if (!gen->dune_water_table.is_empty()) {
		d.water_table.assign(m, -1.0e9f);
	}
	const uint32_t s = uint32_t(gen->seed) * 0x9E3779B1u + 0x2545F491u;
	LocalVector<float> to_face;
	to_face.resize(nx * ny);
	memcpy(to_face.ptr(), job->to_face, sizeof(float) * nx * ny);
	bool fed = false;
	for (int z = 0; z < d.h; z++) {
		for (int x = 0; x < d.w; x++) {
			const int i = z * d.w + x;
			const real_t px = job->lo.x + (x0 + x) * job->dc, pz = job->lo.y + (z0 + z) * job->dc;
			const float g = gen->_ground(px, pz);
			d.base[i] = Math::is_nan(g) ? gen->result_min : g;
			if (!d.water_table.empty()) {
				// The summer table, the year's lowest, sets how deep the wind digs: Kenfig's slack levels run from some
				// 25 cm over the ground in winter to 45 cm under it in summer (Jones et al., Sect. 3.2), so the summer
				// level lies 0.35 m under the mean.
				const float wt = gen->_sample(gen->dune_water_table, px, pz);
				d.water_table[i] = Math::is_nan(wt) ? -1.0e9f : wt - DUNE_SUMMER_DROP;
			}
			const int cx = CLAMP(int(Math::round((px - rp.x) / cs)), 0, nx - 1);
			const int cz = CLAMP(int(Math::round((pz - rp.y) / cs)), 0, ny - 1);
			if (gen->water_body[cz * nx + cx] != 0 || !(g > gen->sea_level + 0.2f) || (!gen->chan_buckets.is_empty() && gen->_apply_channels(px, pz, 1.0e6f) < 1.0e6f - 0.5f)) {
				d.water[i] = 1;
				d.inside[i] = 1;
				continue;
			}
			float bch = gen->_sample(gen->beach, px, pz);
			bch = Math::is_nan(bch) ? 0.0f : bch;
			const float tf = gen->_sample(to_face, px, pz);
			if (!(tf <= gen->dune_belt_width) && bch <= 0.0f) {
				continue;
			}
			d.inside[i] = 1;
			if (bch > 0.5f && g > gen->sea_level + 0.6f) {
				d.supply[i] = job->rate * CLAMP((bch - 0.5f) * 4.0f, 0.0f, 1.0f);
				fed = fed || d.supply[i] > 0.0f;
			}
			// Marram grows behind the beach face (salt spray and swash keep it off the face), patchily.
			// Gaps in it, where blowouts can open.
			const double pt = CLAMP((TerrainErosionFilter::fbm(s, px, pz, 40.0, 3) + 0.25) / 0.4, 0.0, 1.0);
			const double patch = pt * pt * (3.0 - 2.0 * pt);
			const double back = CLAMP(1.0 - 2.0 * double(bch), 0.0, 1.0);
			d.plant_ok[i] = float(double(gen->dune_vegetation) * back * patch);
		}
	}
	if (!fed) {
		return;
	}
	// Run on the box of the belt within the tile only (two cells beyond it): the rest has no sand.
	int ix0 = d.w, iz0 = d.h, ix1 = -1, iz1 = -1;
	for (int i = 0; i < m; i++) {
		if (d.inside[i] && !d.water[i]) {
			ix0 = MIN(ix0, i % d.w);
			iz0 = MIN(iz0, i / d.w);
			ix1 = MAX(ix1, i % d.w);
			iz1 = MAX(iz1, i / d.w);
		}
	}
	ix0 = MAX(ix0 - 2, 0);
	iz0 = MAX(iz0 - 2, 0);
	ix1 = MIN(ix1 + 2, d.w - 1);
	iz1 = MIN(iz1 + 2, d.h - 1);
	TerrainDunes c;
	c.wind_x = d.wind_x;
	c.wind_z = d.wind_z;
	c.cell = d.cell;
	c.w = ix1 - ix0 + 1;
	c.h = iz1 - iz0 + 1;
	if (c.w < 4 || c.h < 4) {
		return;
	}
	const int cm = c.w * c.h;
	c.base.resize(cm);
	c.inside.resize(cm);
	c.water.resize(cm);
	c.supply.resize(cm);
	c.plant_ok.resize(cm);
	if (!d.water_table.empty()) {
		c.water_table.resize(cm);
	}
	for (int z = 0; z < c.h; z++) {
		for (int x = 0; x < c.w; x++) {
			const int j = (z + iz0) * d.w + x + ix0, k = z * c.w + x;
			c.base[k] = d.base[j];
			c.inside[k] = d.inside[j];
			c.water[k] = d.water[j];
			c.supply[k] = d.supply[j];
			c.plant_ok[k] = d.plant_ok[j];
			if (!c.water_table.empty()) {
				c.water_table[k] = d.water_table[j];
			}
		}
	}
	// The tile's sand and plants, from the world cache when this tile's inputs ran before (world_cache.h).
	WorldCacheKey key("dunes");
	c.hash_inputs(gen->dune_steps, [&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
	const String name = key.finish();
	LocalVector<float> packed;
	packed.resize(cm * 2);
	if (WorldCache::load("dunes", name, reinterpret_cast<uint8_t *>(packed.ptr()), sizeof(float) * cm * 2)) {
		c.sand.assign(packed.ptr(), packed.ptr() + cm);
		c.plants.assign(packed.ptr() + cm, packed.ptr() + cm * 2);
	} else {
		c.run(gen->dune_steps);
		memcpy(packed.ptr(), c.sand.data(), sizeof(float) * cm);
		memcpy(packed.ptr() + cm, c.plants.data(), sizeof(float) * cm);
		WorldCache::store("dunes", name, reinterpret_cast<const uint8_t *>(packed.ptr()), sizeof(float) * cm * 2);
	}
	LocalVector<float> &out = (*job->results)[p_tile];
	out.resize(m * 2);
	memset(out.ptr(), 0, sizeof(float) * m * 2);
	for (int z = 0; z < c.h; z++) {
		for (int x = 0; x < c.w; x++) {
			const int j = (z + iz0) * d.w + x + ix0, k = z * c.w + x;
			out[j * 2 + 0] = c.sand[k];
			out[j * 2 + 1] = c.plants[k];
		}
	}
}

// The ground water under the dune belt (docs/ideas/dunes.md "Dune slacks over a water table"): the steady recharge
// mound of an unconfined aquifer, Dupuit-Forchheimer (Bear 1972): with phi = h^2 (h the water table over the sea, the
// aquifer's base taken at sea level), laplacian(phi) = -2 R / K. The sea holds h = 0 and lakes their level; the belt's
// inland edge and the grid's edges pass no water (a divide); the table cannot rise over the ground (it seeps out
// there: the cap). Recharge R is the climate's water surplus (the monthly runoff of the water balance: dune sand sheds
// none over its surface, so all of it soaks in) or river_runoff without a climate. K is measured dune sand (Jones,
// Farr, Low and Etherington, Kenfig: 9.16 m/day, 3.36 to 21.18). Rivers crossing the belt are not drains here (left
// out: no measured bed conductance).
void TerrainGenerator3D::_dune_water_table(const double *p_to_face, double p_belt) {
	dune_water_table.clear();
	const int n = nx * ny;
	constexpr double K = 9.16; // m/day
	const double h2 = double(cell_size) * cell_size;
	LocalVector<int32_t> cells;
	LocalVector<double> phi, cap, src;
	phi.resize(n);
	cap.resize(n);
	src.resize(n);
	LocalVector<int8_t> kind; // 0 off (no flow), 1 solved, 2 fixed
	kind.resize(n);
	for (int i = 0; i < n; i++) {
		phi[i] = 0.0;
		cap[i] = 0.0;
		src[i] = 0.0;
		kind[i] = 0;
		const int wb = water_body[i];
		if (wb == 1) {
			kind[i] = 2;
		} else if (wb >= 2 && wb - 2 < int(lake_info.size())) {
			const double lv = MAX(double(lake_info[wb - 2].level) - double(sea_level), 0.0);
			phi[i] = lv * lv;
			kind[i] = 2;
		} else if (wb == 0 && p_to_face[i] <= p_belt) {
			const int x = i % nx, z = i / nx;
			const real_t px = result_rect.position.x + x * cell_size, pz = result_rect.position.y + z * cell_size;
			double r = 0.0; // mm a year
			if (runoff_n > 0) {
				for (int m = 0; m < 12; m++) {
					r += MAX(double(_runoff_sample(m, px, pz)), 0.0);
				}
			} else {
				r = double(river_runoff);
			}
			// The cap: the final ground under the node (the coast's shaping and plains sit in it, not in heights).
			const float gf = _ground(px, pz);
			const double g = MAX(double(Math::is_nan(gf) ? heights[i] : MIN(heights[i], gf)) - double(sea_level), 0.0);
			cap[i] = g * g;
			src[i] = 2.0 * (r * 1.0e-3 / 365.25) / K * h2;
			kind[i] = 1;
			cells.push_back(i);
		}
	}
	if (cells.is_empty()) {
		return;
	}
	// Successive over-relaxation; the belt is a few hundred metres across, so it settles in some hundreds of sweeps.
	constexpr double OMEGA = 1.85;
	for (int it = 0; it < 20000; it++) {
		double change = 0.0;
		for (const int32_t i : cells) {
			const int x = i % nx, z = i / nx;
			const int nb[4] = { x > 0 ? i - 1 : -1, x < nx - 1 ? i + 1 : -1, z > 0 ? i - nx : -1, z < ny - 1 ? i + nx : -1 };
			// A no-flow neighbour mirrors phi[i]: the stencil solved for phi[i] keeps only the open ones.
			int open = 0;
			double fixed = 0.0;
			for (const int j : nb) {
				if (j >= 0 && kind[j] != 0) {
					open++;
					fixed += phi[j];
				}
			}
			if (open == 0) {
				continue;
			}
			const double next = MIN(MAX((fixed + src[i]) / open, 0.0), cap[i]);
			const double v = MIN(MAX(phi[i] + OMEGA * (next - phi[i]), 0.0), cap[i]);
			change = MAX(change, Math::abs(v - phi[i]));
			phi[i] = v;
		}
		if (change < 1.0e-6) {
			break;
		}
	}
	dune_water_table.resize(n);
	for (int i = 0; i < n; i++) {
		dune_water_table[i] = kind[i] == 0 ? NAN : float(double(sea_level) + Math::sqrt(phi[i])); // the sea and lakes: their level
	}
}

void TerrainGenerator3D::_build_dunes() {
	sand_interdune_dirty = true;
	dune_cover_dirty = true;
	dune_sand.clear();
	dune_plants.clear();
	dune_cover.clear();
	dune_water_table.clear();
	dune_nx = dune_nz = 0;
	last_dune_msec = 0.0;
	last_dune_volume = 0.0;
	last_dune_max = 0.0;
	const int n = nx * ny;
	if (!dunes_enabled || dune_steps <= 0 || dune_supply <= 0.0 || nx < 3 || ny < 3 || beach.size() != uint32_t(n) || water_body.size() != uint32_t(n)) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// The belt: land within dune_belt_width of a beach face.
	std::vector<uint8_t> face(n, 0);
	bool any = false;
	for (int i = 0; i < n; i++) {
		face[i] = beach[i] > 0.5f && water_body[i] == 0;
		any = any || face[i];
	}
	if (!any) {
		return;
	}
	std::vector<double> to_face;
	TerrainCoast::distance(nx, ny, cell_size, face.data(), to_face);
	LocalVector<float> to_face_f;
	to_face_f.resize(n);
	for (int i = 0; i < n; i++) {
		to_face_f[i] = float(MIN(to_face[i], 1.0e9));
	}
	const double belt = double(dune_belt_width) + cell_size;
	int bx0 = nx, bz0 = ny, bx1 = -1, bz1 = -1;
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const int i = z * nx + x;
			if (to_face[i] <= belt && water_body[i] == 0) {
				bx0 = MIN(bx0, x);
				bz0 = MIN(bz0, z);
				bx1 = MAX(bx1, x);
				bz1 = MAX(bz1, z);
			}
		}
	}
	if (bx1 < bx0) {
		return;
	}
	if (dune_slacks) {
		_dune_water_table(to_face.data(), belt);
	}
	// The grid: the belt's box, a cell beyond it on every side; coarser if it would pass sixteen million nodes.
	const Vector2 lo = result_rect.position + Vector2(MAX(bx0 - 1, 0), MAX(bz0 - 1, 0)) * cell_size;
	const Vector2 hi = result_rect.position + Vector2(MIN(bx1 + 1, nx - 1), MIN(bz1 + 1, ny - 1)) * cell_size;
	double dc = MAX(double(dune_cell), 0.5);
	while (((hi.x - lo.x) / dc + 1.0) * ((hi.y - lo.y) / dc + 1.0) > 1.6e7) {
		dc *= 1.25;
	}
	const int w = int((hi.x - lo.x) / dc) + 1;
	const int h = int((hi.y - lo.y) / dc) + 1;
	if (w < 8 || h < 8) {
		return;
	}
	// Tiles of 512 m with 128 m aprons (a slab travels some 70 m in a step; dunes reach past the apron only as a
	// blend).
	const int core = MAX(int(Math::round(512.0 / dc)), 16);
	const int apron = MAX(int(Math::round(128.0 / dc)), 4);
	const int tiles_x = (w + core - 1) / core;
	const int tiles_z = (h + core - 1) / core;
	LocalVector<LocalVector<float>> results;
	results.resize(tiles_x * tiles_z);
	DuneJob job{ this, lo, dc, w, h, tiles_x, core, apron, float(double(dune_supply) / (double(dune_steps) * MAX(double(beach_width), 10.0))), to_face_f.ptr(), face.data(), &results };
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_dune_tile, &job, tiles_x * tiles_z, -1, true, SNAME("TerrainGenerator3D dunes"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	// Blend the tiles: full weight in a tile's core, falling to nothing across the outer half of its apron (the
	// grid's edges are no tile border).
	const int m = w * h;
	LocalVector<float> acc_s, acc_v, wsum;
	acc_s.resize(m);
	acc_v.resize(m);
	wsum.resize(m);
	memset(acc_s.ptr(), 0, sizeof(float) * m);
	memset(acc_v.ptr(), 0, sizeof(float) * m);
	memset(wsum.ptr(), 0, sizeof(float) * m);
	bool sand_any = false;
	for (int t = 0; t < tiles_x * tiles_z; t++) {
		const int tx = t % tiles_x, tz = t / tiles_x;
		const int x0 = MAX(tx * core - apron, 0), z0 = MAX(tz * core - apron, 0);
		const int x1 = MIN((tx + 1) * core + apron, w - 1), z1 = MIN((tz + 1) * core + apron, h - 1);
		const int tw = x1 - x0 + 1;
		const LocalVector<float> &r = results[t];
		sand_any = sand_any || !r.is_empty();
		auto ramp = [&](int p_i, int p_lo, int p_hi, int p_end) -> float {
			const float a = p_lo == 0 ? 1.0f : CLAMP(float(p_i - p_lo) / (0.5f * apron) - 0.5f, 0.0f, 1.0f);
			const float b = p_hi == p_end ? 1.0f : CLAMP(float(p_hi - p_i) / (0.5f * apron) - 0.5f, 0.0f, 1.0f);
			return MIN(a, b);
		};
		for (int z = z0; z <= z1; z++) {
			const float wz = ramp(z, z0, z1, h - 1);
			for (int x = x0; x <= x1; x++) {
				const float wt = MIN(wz, ramp(x, x0, x1, w - 1));
				if (wt <= 0.0f) {
					continue;
				}
				const int i = z * w + x;
				wsum[i] += wt;
				if (!r.is_empty()) {
					const int k = (z - z0) * tw + (x - x0);
					acc_s[i] += wt * r[k * 2 + 0];
					acc_v[i] += wt * r[k * 2 + 1];
				}
			}
		}
	}
	if (!sand_any) {
		last_dune_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
		return;
	}
	dune_sand.resize(m);
	dune_plants.resize(m);
	double vol = 0.0, mx = 0.0;
	for (int i = 0; i < m; i++) {
		const float inv = wsum[i] > 0.0f ? 1.0f / wsum[i] : 0.0f;
		// Fade the sand out over the grid's last cells so the ground has no step at its edge.
		const int x = i % w, z = i / w;
		const int edge = MIN(MIN(x, w - 1 - x), MIN(z, h - 1 - z));
		const float keep = CLAMP(float(edge) / 4.0f, 0.0f, 1.0f);
		dune_sand[i] = acc_s[i] * inv * keep;
		dune_plants[i] = acc_v[i] * inv;
		vol += double(dune_sand[i]) * dc * dc;
		mx = MAX(mx, double(dune_sand[i]));
	}
	dune_nx = w;
	dune_nz = h;
	dune_origin = lo;
	dune_grid_cell = dc;
	// The geology's sand: loose sand at the surface where it lies 20 cm or more, under the marram too. A dune's plants
	// stand on sand: the ground between the tussocks of yellow and fixed dunes stays sand for a century or more (its
	// humus reaches about 1% only after some 100 to 300 years: Salisbury 1925, J. Ecol. 13, 322; Olson 1958, Bot.
	// Gaz. 119, 125), so the plants' own colour comes from the plants, not from a soil under them.
	dune_cover.resize(n);
	for (int i = 0; i < n; i++) {
		const real_t px = result_rect.position.x + (i % nx) * cell_size, pz = result_rect.position.y + (i / nx) * cell_size;
		const float sd = _dune_sample(dune_sand, px, pz);
		dune_cover[i] = CLAMP(sd / 0.2f, 0.0f, 1.0f);
	}
	Ref<Image> geo = get_geology_image();
	if (geology_texture.is_valid() && geo.is_valid() && geology_texture->get_width() == nx && geology_texture->get_height() == ny) {
		geology_texture->update(geo);
	}
	last_dune_volume = vol;
	last_dune_max = mx;
	last_dune_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	print_verbose(vformat("TerrainGenerator3D: dunes on %dx%d at %.1f m in %d tiles, %.0f m3, highest %.1f m, %.0f ms (world cache: %d pieces loaded, %d stored so far).", w, h, dc, tiles_x * tiles_z, vol, mx, last_dune_msec, int64_t(WorldCache::get_loaded()), int64_t(WorldCache::get_stored())));
}

// Desert sand seas: TerrainDuneSea (Paris et al. 2019, with the wind's shear over the dunes after Kroy 2002) over
// sand_sea_rect on cells of sand_sea_scale, heights in the
// same unit (so the dunes keep their angles at any scale), over the generated ground: the sand fills hollows and
// slides off slopes past its repose. The grid wraps; the sand thins out over sand_sea_edge at the rect's edge, off
// water and out of river channels. The bands of each phase run on the
// worker threads; a seed gives the same dunes on any number of them.
struct SandSeaJob {
	TerrainDuneSea *sea;
	int step;
	int phase;
};

void TerrainGenerator3D::_sand_sea_band(void *p_job, uint32_t p_band) {
	SandSeaJob *job = static_cast<SandSeaJob *>(p_job);
	job->sea->run_band(job->step, int(p_band) * 2 + job->phase);
}

// The wind's shear over the sand, 16 rows a task.
void TerrainGenerator3D::_sand_sea_shear(void *p_sea, uint32_t p_part) {
	TerrainDuneSea *sea = static_cast<TerrainDuneSea *>(p_sea);
	sea->shear_rows(int(p_part) * 16, MIN(int(p_part + 1) * 16, sea->h));
}

// Catmull-Rom over the 4x4 cells round a point of the grid (grid units): bilinear drew each cell as flat facets (a
// dune's crest a polyline of 4 m straight ridges); the cubic keeps the cells' values and runs smooth between them.
real_t TerrainGenerator3D::_sea_cubic(real_t p_gx, real_t p_gz) const {
	const real_t gx = CLAMP(p_gx, real_t(0.0), real_t(sea_nx - 1)), gz = CLAMP(p_gz, real_t(0.0), real_t(sea_nz - 1));
	const int x0 = MIN(int(gx), sea_nx - 2);
	const int z0 = MIN(int(gz), sea_nz - 2);
	const real_t fx = gx - x0, fz = gz - z0;
	const float *g = sea_sand.ptr();
	auto w4 = [](real_t t, real_t *w) {
		const real_t t2 = t * t, t3 = t2 * t;
		w[0] = 0.5 * (-t3 + 2.0 * t2 - t);
		w[1] = 0.5 * (3.0 * t3 - 5.0 * t2 + 2.0);
		w[2] = 0.5 * (-3.0 * t3 + 4.0 * t2 + t);
		w[3] = 0.5 * (t3 - t2);
	};
	real_t wx[4], wz[4];
	w4(fx, wx);
	w4(fz, wz);
	real_t v = 0.0;
	for (int j = 0; j < 4; j++) {
		const int zz = CLAMP(z0 - 1 + j, 0, sea_nz - 1) * sea_nx;
		real_t row = 0.0;
		for (int i = 0; i < 4; i++) {
			row += wx[i] * real_t(g[zz + CLAMP(x0 - 1 + i, 0, sea_nx - 1)]);
		}
		v += wz[j] * row;
	}
	return v;
}

float TerrainGenerator3D::_sea_sample(real_t p_x, real_t p_z) const {
	if (sea_nx < 2 || sea_nz < 2 || sea_sand.size() != uint32_t(sea_nx * sea_nz)) {
		return 0.0f;
	}
	real_t gx = (p_x - sea_origin.x) / sea_cell;
	real_t gz = (p_z - sea_origin.y) / sea_cell;
	if (gx < 0.0 || gz < 0.0 || gx > real_t(sea_nx - 1) || gz > real_t(sea_nz - 1)) {
		return 0.0f;
	}
	// Crest-line sinuosity: a transverse brink is never ruler-straight. It meanders over tens of metres and scallops
	// over ten or so where the slip face's grainflows cut back into it (Hunter 1977; Ewing, Kocurek and Lake 2006 for
	// crest-line defects). The cells resolve neither, so the whole sea is shifted along the wind by a smooth noise of
	// the along-crest coordinate: up to 0.6 cell (some 2.4 m) over 10 cells and 0.18 cell over 3.5. A shift along
	// the wind only moves each crest and slip face downwind or back; the stoss and the flats barely change.
	if (sea_brink_dir != Vector2()) {
		const real_t s = -gx * sea_brink_dir.y + gz * sea_brink_dir.x;
		auto n1 = [](real_t p_s, uint32_t p_k) {
			const real_t fl = Math::floor(p_s);
			const int64_t i = int64_t(fl);
			auto hsh = [p_k](int64_t p_i) {
				uint32_t h = uint32_t(p_i) * 0x9E3779B1u ^ (p_k * 0x85EBCA77u);
				h ^= h >> 15;
				h *= 0x2C1B3C6Du;
				h ^= h >> 12;
				h *= 0x297A2D39u;
				h ^= h >> 15;
				return real_t(h) * real_t(1.0 / 4294967295.0) * 2.0 - 1.0;
			};
			real_t f = p_s - fl;
			f = f * f * (3.0 - 2.0 * f);
			return Math::lerp(real_t(hsh(i)), real_t(hsh(i + 1)), f);
		};
		const uint32_t k = uint32_t(seed) * 2654435761u;
		const real_t shift = 0.6 * n1(s / 10.0, k + 1u) + 0.18 * n1(s / 3.5 + 0.37, k + 2u);
		gx = CLAMP(gx + sea_brink_dir.x * shift, real_t(0.0), real_t(sea_nx - 1));
		gz = CLAMP(gz + sea_brink_dir.y * shift, real_t(0.0), real_t(sea_nz - 1));
	}
	real_t v = _sea_cubic(gx, gz);
	// The brink: a transverse dune's crest is a sharp break between the long stoss and the slip face, narrower than a
	// cell, which any interpolation of the cells rounds into a dome. Along the wind, where the sand rises into a span
	// and drops steeply out of it (past about 20 degrees), the surface there is the lower of the stoss line carried on
	// and the slip face carried back: they meet in a sharp crest inside the span (a crest-line reconstruction, as
	// ENO schemes keep shocks sharp by extrapolating each side instead of interpolating across).
	if (sea_brink_dir != Vector2()) {
		const real_t ux = sea_brink_dir.x, uz = sea_brink_dir.y;
		const real_t t = gx * ux + gz * uz;
		const real_t f = t - Math::floor(t);
		real_t hk[4];
		for (int k = 0; k < 4; k++) {
			const real_t d = real_t(k - 1) - f;
			hk[k] = _sea_cubic(gx + ux * d, gz + uz * d);
		}
		const real_t rise = hk[1] - hk[0], drop = hk[2] - hk[3];
		if (rise > 0.0 && drop > 0.35 * sea_cell && drop > rise) {
			v = MAX(v, MIN(hk[1] + rise * f, hk[2] + drop * (1.0 - f)));
		}
	}
	return float(MAX(v, real_t(0.0)));
}

void TerrainGenerator3D::_build_sand_sea() {
	sand_interdune_dirty = true;
	sea_sand.clear();
	sea_cover.clear();
	sea_mask.clear();
	nebkhas.clear();
	neb_buckets.clear();
	neb_bx = neb_bz = 0;
	sea_nx = sea_nz = 0;
	last_sand_sea_msec = 0.0;
	last_sand_sea_max = 0.0;
	const int n = nx * ny;
	if (!sand_seas_enabled || sand_sea_steps <= 0 || sand_sea_depth <= 0.0 || nx < 3 || ny < 3 || heights.size() != uint32_t(n)) {
		return;
	}
	const Rect2 r = sand_sea_rect.intersection(result_rect);
	if (r.size.x <= 0.0 || r.size.y <= 0.0) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// Cells of sand_sea_scale, coarser past 1024 a side (the dunes grow with them).
	double sc = double(sand_sea_scale);
	while (MAX(r.size.x, r.size.y) / sc > 1024.0) {
		sc *= 1.25;
	}
	const int w = MAX(int(Math::ceil(r.size.x / sc)) + 1, 16);
	const int h = MAX(int(Math::ceil(r.size.y / sc)) + 1, 16);
	// The mask (sand_sea_mask), stretched over the rect and resampled on the grid: the sand lies only where it is set,
	// for ergs whose outline follows basins or a drawn shape instead of the rect.
	sea_mask.clear();
	if (sand_sea_mask.is_valid() && !sand_sea_mask->is_empty()) {
		Ref<Image> m = sand_sea_mask->duplicate();
		if (m->is_compressed()) {
			m->decompress();
		}
		const int mw = m->get_width(), mh = m->get_height();
		const Rect2 full = sand_sea_rect;
		sea_mask.resize(w * h);
		for (int z = 0; z < h; z++) {
			for (int x = 0; x < w; x++) {
				const real_t u = CLAMP((r.position.x + x * sc - full.position.x) / full.size.x * mw - 0.5, 0.0, mw - 1.0);
				const real_t v = CLAMP((r.position.y + z * sc - full.position.y) / full.size.y * mh - 0.5, 0.0, mh - 1.0);
				const int u0 = MIN(int(u), mw - 1), v0 = MIN(int(v), mh - 1);
				const int u1 = MIN(u0 + 1, mw - 1), v1 = MIN(v0 + 1, mh - 1);
				const real_t fu = u - u0, fv = v - v0;
				const real_t a = Math::lerp(m->get_pixel(u0, v0).r, m->get_pixel(u1, v0).r, float(fu));
				const real_t b = Math::lerp(m->get_pixel(u0, v1).r, m->get_pixel(u1, v1).r, float(fu));
				sea_mask[z * w + x] = float(CLAMP(Math::lerp(a, b, fv), real_t(0.0), real_t(1.0)));
			}
		}
	}
	TerrainDuneSea sea;
	sea.w = w;
	sea.h = h;
	sea.seed = uint64_t(uint32_t(seed)) * 0x9E3779B97F4A7C15ull + 0x5EA5A5A5ull;
	sea.sand.assign(w * h, 0.0f);
	// The ground under the sand, in cells of height: the sand fills its hollows and leaves what stands above it bare.
	// Toward the edge it eases to the mean, so the wrapped grid has no step (the sand fades out there anyway).
	const double edge = MAX(double(sand_sea_edge), sc);
	LocalVector<float> keep_edge;
	keep_edge.resize(w * h);
	sea.base.resize(w * h);
	double base_mean = 0.0;
	for (int z = 0; z < h; z++) {
		for (int x = 0; x < w; x++) {
			const real_t px = r.position.x + x * sc, pz = r.position.y + z * sc;
			const double d = MIN(MIN(px - r.position.x, r.position.x + r.size.x - px), MIN(pz - r.position.y, r.position.y + r.size.y - pz));
			double k = CLAMP(d / edge, 0.0, 1.0);
			keep_edge[z * w + x] = float(k * k * (3.0 - 2.0 * k)) * (sea_mask.is_empty() ? 1.0f : sea_mask[z * w + x]);
			sea.base[z * w + x] = float(_sample(heights, px, pz) / sc);
			base_mean += sea.base[z * w + x];
		}
	}
	base_mean /= double(w * h);
	for (int i = 0; i < w * h; i++) {
		sea.base[i] = float(base_mean + (sea.base[i] - base_mean) * keep_edge[i]);
	}
	const double turn = Math::deg_to_rad(double(sand_sea_wind_angle));
	auto wind = [&](double p_deg, double p_speed, double p_share) {
		const double a = turn + Math::deg_to_rad(p_deg);
		return TerrainDuneSea::Wind{ p_speed * TerrainDMath::cos(a), p_speed * TerrainDMath::sin(a), p_share };
	};
	const double depth = double(sand_sea_depth) / sc;
	LocalVector<float> sea_core;
	// The start: an even cover with a little noise (Paris 2019), or for barchans the same sand gathered in low
	// cones some 8 to 16 cells across.
	uint64_t ctr = 0;
	auto uni = [&]() {
		uint64_t z = (sea.seed ^ 0xC0FFEEull) + (++ctr) * 0x9E3779B97F4A7C15ull;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		z ^= z >> 31;
		return double(z >> 11) * (1.0 / 9007199254740992.0);
	};
	sea_brink_dir = (sand_sea_kind == SAND_SEA_BARCHAN || sand_sea_kind == SAND_SEA_TRANSVERSE) ? Vector2(TerrainDMath::cos(turn), TerrainDMath::sin(turn)) : Vector2();
	switch (sand_sea_kind) {
		case SAND_SEA_BARCHAN:
			sea.winds = { wind(0.0, 3.0, 1.0) };
			break;
		case SAND_SEA_LINEAR:
			sea.winds = { wind(-60.0, 3.0, 1.0), wind(60.0, 3.0, 1.0) };
			break;
		case SAND_SEA_STAR:
			sea.winds = { wind(0.0, 3.0, 1.0), wind(120.0, 3.0, 1.0), wind(240.0, 3.0, 1.0) };
			sea.wind_period = 60;
			break;
		default:
			sea.winds = { wind(0.0, 3.0, 1.0) };
			break;
	}
	if (sand_sea_kind == SAND_SEA_BARCHAN) {
		const double cone_h = 3.0;
		double placed = 0.0;
		const double want = depth * w * h;
		for (int k = 0; k < 100000 && placed < want; k++) {
			const double cx = uni() * w, cz = uni() * h, rad = 8.0 + 8.0 * uni();
			const int ri = int(Math::ceil(rad));
			for (int dz = -ri; dz <= ri; dz++) {
				for (int dx = -ri; dx <= ri; dx++) {
					const double q = rad - Math::sqrt(double(dx * dx + dz * dz));
					if (q > 0.0) {
						const int x = ((int(cx) + dx) % w + w) % w, z = ((int(cz) + dz) % h + h) % h;
						sea.sand[z * w + x] += float(q * cone_h / rad);
						placed += q * cone_h / rad;
					}
				}
			}
		}
	} else {
		for (int i = 0; i < w * h; i++) {
			sea.sand[i] = float(depth * (0.75 + 0.5 * uni())) * (sea_mask.is_empty() ? 1.0f : sea_mask[i]);
		}
	}
	auto run_sea = [](TerrainDuneSea &p_sea, int p_steps) {
		const int bands = p_sea.band_count();
		for (int step = 0; step < p_steps; step++) {
			if (p_sea.begin_shear(step)) {
				WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sand_sea_shear, &p_sea, (p_sea.h + 15) / 16, -1, true, SNAME("TerrainGenerator3D sand shear"));
				WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
			}
			if (bands == 0) {
				p_sea.run_band(step, 0);
				continue;
			}
			for (int phase = 0; phase < 2; phase++) {
				SandSeaJob job{ &p_sea, step, phase };
				WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sand_sea_band, &job, bands / 2, -1, true, SNAME("TerrainGenerator3D sand sea"));
				WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
			}
		}
	};
	// Compound dunes (docs/ideas/dunes.md, "Compound dunes"): the large dunes of big ergs (draa, megadunes, some
	// 300-1000 m apart and 50-150 m high) carry smaller dunes of the ordinary size on their flanks (Wilson 1972;
	// Lancaster 1988, 1995 for the Namib; Kocurek and Ewing 2005). The draa are old: their cores hold still while
	// the small dunes migrate over them (Bristow, Bugler and Parker 2000: Namib linear draa with stabilised cores;
	// Lancaster 1988). So the sea is grown twice. First twice the steps on a grid of twice the cell (a quarter of
	// the cells): the draa. Upsampled, 0.6 of that sand becomes a still core (added to the ground the sand moves
	// over) and a fresh cover of 0.6 of the depth, with the usual noise, runs the full steps on the full grid:
	// the ordinary dunes form over the draa as they do over hills. The result is core plus cover. About 1.6 times
	// the plain sea's time. Not for barchans (a thin cover: they stay single crescents on a bare floor).
	const int coarse_steps = (sand_sea_compound && sand_sea_kind != SAND_SEA_BARCHAN && w >= 64 && h >= 64) ? 2 * sand_sea_steps : 0;
	if (coarse_steps > 0) {
		TerrainDuneSea cs = sea;
		const int cw = (w + 1) / 2, ch = (h + 1) / 2;
		cs.w = cw;
		cs.h = ch;
		cs.shear.clear();
		cs.base.assign(cw * ch, 0.0f);
		cs.sand.assign(cw * ch, 0.0f);
		for (int z = 0; z < ch; z++) {
			for (int x = 0; x < cw; x++) {
				double b = 0.0, sd = 0.0;
				int k = 0;
				for (int dz = 0; dz < 2; dz++) {
					for (int dx = 0; dx < 2; dx++) {
						const int fx = MIN(2 * x + dx, w - 1), fz = MIN(2 * z + dz, h - 1);
						b += sea.base[fz * w + fx];
						sd += sea.sand[fz * w + fx];
						k++;
					}
				}
				// Heights in cells: a coarse cell is two fine ones.
				cs.base[z * cw + x] = float(0.5 * b / k);
				cs.sand[z * cw + x] = float(0.5 * sd / k);
			}
		}
		run_sea(cs, coarse_steps);
		// Back to the full grid: bilinear, wrapped as the sea is, at the fine cell's height scale; 0.6 of it the core.
		sea_core.resize(w * h);
		for (int z = 0; z < h; z++) {
			for (int x = 0; x < w; x++) {
				const double gx = 0.5 * x, gz = 0.5 * z;
				const int x0 = int(gx), z0 = int(gz);
				const double fx = gx - x0, fz = gz - z0;
				auto S = [&](int a, int b) { return double(cs.sand[((b % ch + ch) % ch) * cw + (a % cw + cw) % cw]); };
				const double v = (1 - fx) * (1 - fz) * S(x0, z0) + fx * (1 - fz) * S(x0 + 1, z0) + (1 - fx) * fz * S(x0, z0 + 1) + fx * fz * S(x0 + 1, z0 + 1);
				const int i = z * w + x;
				sea_core[i] = float(MAX(2.0 * v, 0.0) * 0.6);
				sea.base[i] += sea_core[i];
				sea.sand[i] = float(depth * 0.6 * (0.75 + 0.5 * uni())) * (sea_mask.is_empty() ? 1.0f : sea_mask[i]);
			}
		}
	}
	run_sea(sea, sand_sea_steps);
	// The result: one 1-2-1 smoothing pass (the slabs leave a speckle a cell wide), in metres, thinned out at the
	// edge, on steep ground and on water.
	sea_sand.resize(w * h);
	double mx = 0.0;
	// Rivers keep their channels open through the erg (they flush the sand out; a dune field dams only small
	// streams): no sand where more than about a square kilometre drains, the banks easing out over some 50 m (one
	// cell's dilation, then two box blurs) so the sand stands back from the water below its repose.
	LocalVector<float> river_gap;
	if (drainage.size() == uint32_t(n)) {
		river_gap.resize(n);
		LocalVector<float> tmp;
		tmp.resize(n);
		for (int i = 0; i < n; i++) {
			tmp[i] = float(Math::smoothstep(3.0e5, 1.0e6, double(drainage[i])));
		}
		for (int pass = 0; pass < 3; pass++) {
			for (int gz = 0; gz < ny; gz++) {
				for (int gx = 0; gx < nx; gx++) {
					float acc = 0.0f, mxv = 0.0f;
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							const float v = tmp[CLAMP(gz + dz, 0, ny - 1) * nx + CLAMP(gx + dx, 0, nx - 1)];
							acc += v;
							mxv = MAX(mxv, v);
						}
					}
					river_gap[gz * nx + gx] = pass == 0 ? mxv : acc / 9.0f;
				}
			}
			for (int i = 0; i < n; i++) {
				tmp[i] = river_gap[i];
			}
		}
	}
	for (int z = 0; z < h; z++) {
		for (int x = 0; x < w; x++) {
			double acc = 0.0;
			for (int dz = -1; dz <= 1; dz++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int ii = ((z + dz + h) % h) * w + (x + dx + w) % w;
					acc += (2 - dz * dz) * (2 - dx * dx) * (sea.sand[ii] + (sea_core.is_empty() ? 0.0f : sea_core[ii]));
				}
			}
			const real_t px = r.position.x + x * sc, pz = r.position.y + z * sc;
			double keep = keep_edge[z * w + x];
			if (water_body.size() == uint32_t(n)) {
				const int gi = CLAMP(int(Math::round((pz - result_rect.position.y) / cell_size)), 0, ny - 1) * nx + CLAMP(int(Math::round((px - result_rect.position.x) / cell_size)), 0, nx - 1);
				keep *= water_body[gi] != 0 ? 0.0 : 1.0;
			}
			if (!river_gap.is_empty()) {
				keep *= 1.0 - CLAMP(1.5 * double(_sample(river_gap, px, pz)), 0.0, 1.0);
			}
			const float v = float(acc / 16.0 * sc * keep);
			sea_sand[z * w + x] = v;
			mx = MAX(mx, double(v));
		}
	}
	// The stoss and the interdune flats smoothed further (ten more passes): the slabs leave lumps a few cells
	// across there that read as noise mounds from afar, while a real stoss is smooth under its ripples. Not where
	// the sand stands steeper than about 17 degrees to any neighbour (slip faces, brinks and their foot), so the
	// crests stay sharp.
	{
		LocalVector<float> tmp;
		tmp.resize(w * h);
		const float lim = float(0.3 * sc), full = float(0.2 * sc);
		for (int pass = 0; pass < 10; pass++) {
			for (int z = 0; z < h; z++) {
				for (int x = 0; x < w; x++) {
					const int i = z * w + x;
					const float c = sea_sand[i];
					float acc = 0.0f, steep = 0.0f;
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							const float v = sea_sand[CLAMP(z + dz, 0, h - 1) * w + CLAMP(x + dx, 0, w - 1)];
							acc += float((2 - dz * dz) * (2 - dx * dx)) * v;
							steep = MAX(steep, Math::abs(v - c));
						}
					}
					const float k = CLAMP((lim - steep) / (lim - full), 0.0f, 1.0f);
					tmp[i] = Math::lerp(c, acc / 16.0f, k);
				}
			}
			for (int i = 0; i < w * h; i++) {
				sea_sand[i] = tmp[i];
			}
		}
	}
	// What is left on the stoss are lumps 5 to 10 cells across (20-40 m), a few metres high: from a low camera they
	// read as soft mounds hiding the crests. A wide normalized convolution (Knutsson and Westin 1993) over the stoss
	// and flats only: cells within two of a slip face (sand dropping downwind past about 29 degrees) weigh
	// nothing, so neither the crest nor the face is pulled into the average, and the result blends in over two
	// more cells. Three box passes of radius 3, near a Gaussian of 3.5 cells.
	{
		LocalVector<float> face, wgt, tmp;
		face.resize(w * h);
		// A slip face drops downwind at the angle of repose (32-34 degrees); a lump's flanks are rarely past 29.
		// Without one wind (linear, star seas) any steep drop counts.
		const float drop = float(0.55 * sc);
		const Vector2 u = sea_brink_dir;
		auto at = [&](real_t p_x, real_t p_z) {
			const int x0 = CLAMP(int(Math::floor(p_x)), 0, w - 2), z0 = CLAMP(int(Math::floor(p_z)), 0, h - 2);
			const float fx = float(CLAMP(p_x - x0, real_t(0.0), real_t(1.0))), fz = float(CLAMP(p_z - z0, real_t(0.0), real_t(1.0)));
			const float a = Math::lerp(sea_sand[z0 * w + x0], sea_sand[z0 * w + x0 + 1], fx);
			const float b = Math::lerp(sea_sand[(z0 + 1) * w + x0], sea_sand[(z0 + 1) * w + x0 + 1], fx);
			return Math::lerp(a, b, fz);
		};
		for (int z = 0; z < h; z++) {
			for (int x = 0; x < w; x++) {
				const float c = sea_sand[z * w + x];
				float steep = 0.0f;
				if (u != Vector2()) {
					steep = MAX(c - at(x + u.x, z + u.y), at(x - u.x, z - u.y) - c);
				} else {
					for (int dz = -1; dz <= 1; dz++) {
						for (int dx = -1; dx <= 1; dx++) {
							steep = MAX(steep, Math::abs(sea_sand[CLAMP(z + dz, 0, h - 1) * w + CLAMP(x + dx, 0, w - 1)] - c));
						}
					}
				}
				face[z * w + x] = steep > drop ? 1.0f : 0.0f;
			}
		}
		tmp.resize(w * h);
		auto box = [&](LocalVector<float> &p_v, int p_r, bool p_max) {
			for (int axis = 0; axis < 2; axis++) {
				for (int z = 0; z < h; z++) {
					for (int x = 0; x < w; x++) {
						float acc = 0.0f;
						for (int d = -p_r; d <= p_r; d++) {
							const int xx = axis == 0 ? CLAMP(x + d, 0, w - 1) : x;
							const int zz = axis == 1 ? CLAMP(z + d, 0, h - 1) : z;
							const float v = p_v[zz * w + xx];
							acc = p_max ? MAX(acc, v) : acc + v;
						}
						tmp[z * w + x] = p_max ? acc : acc / float(2 * p_r + 1);
					}
				}
				for (int i = 0; i < w * h; i++) {
					p_v[i] = tmp[i];
				}
			}
		};
		box(face, 2, true); // within two cells of a face
		// Nor where the ground stands bare (hills out of the sand, the river gaps): their edges stay where they are.
		// First-order normalized convolution (Westin, Knutsson and Kikinis 1994): a weighted plane fit in each
		// window rather than a weighted mean, so the stoss keeps its ramp right up to the excluded crest (a plain
		// mean there pulled the stoss down and left a steep riser just upwind of the brink).
		const float thin = float(0.5);
		wgt.resize(w * h);
		LocalVector<double> f[9]; // sums of w, wx, wz, wxx, wxz, wzz, wv, wvx, wvz (x, z in cells)
		for (int k = 0; k < 9; k++) {
			f[k].resize(w * h);
		}
		for (int z = 0; z < h; z++) {
			for (int x = 0; x < w; x++) {
				const int i = z * w + x;
				wgt[i] = (1.0f - face[i]) * CLAMP(sea_sand[i] / thin - 1.0f, 0.0f, 1.0f);
				const double ww = wgt[i], v = sea_sand[i];
				f[0][i] = ww;
				f[1][i] = ww * x;
				f[2][i] = ww * z;
				f[3][i] = ww * x * x;
				f[4][i] = ww * x * z;
				f[5][i] = ww * z * z;
				f[6][i] = ww * v;
				f[7][i] = ww * v * x;
				f[8][i] = ww * v * z;
			}
		}
		LocalVector<double> dtmp;
		dtmp.resize(w * h);
		auto dbox = [&](LocalVector<double> &p_v, int p_r) {
			for (int axis = 0; axis < 2; axis++) {
				for (int z = 0; z < h; z++) {
					for (int x = 0; x < w; x++) {
						double acc = 0.0;
						for (int d = -p_r; d <= p_r; d++) {
							const int xx = axis == 0 ? x + d : x;
							const int zz = axis == 1 ? z + d : z;
							if (xx >= 0 && zz >= 0 && xx < w && zz < h) {
								acc += p_v[zz * w + xx]; // outside the grid weighs nothing (no clamped copies)
							}
						}
						dtmp[z * w + x] = acc / double(2 * p_r + 1);
					}
				}
				for (int i = 0; i < w * h; i++) {
					p_v[i] = dtmp[i];
				}
			}
		};
		for (int k = 0; k < 9; k++) {
			for (int pass = 0; pass < 3; pass++) {
				dbox(f[k], 3);
			}
		}
		box(face, 1, false); // the blend out from the faces
		box(face, 1, false);
		for (int z = 0; z < h; z++) {
			for (int x = 0; x < w; x++) {
				const int i = z * w + x;
				const double s0 = f[0][i];
				if (s0 < 0.05) {
					continue;
				}
				// The plane a + b (X - x) + c (Z - z) fitted about this cell: moments taken about it.
				const double mx = f[1][i] / s0 - x, mz = f[2][i] / s0 - z;
				const double sxx = f[3][i] / s0 - 2.0 * x * f[1][i] / s0 + double(x) * x;
				const double sxz = f[4][i] / s0 - x * f[2][i] / s0 - z * f[1][i] / s0 + double(x) * z;
				const double szz = f[5][i] / s0 - 2.0 * z * f[2][i] / s0 + double(z) * z;
				const double mv = f[6][i] / s0;
				const double svx = f[7][i] / s0 - x * mv, svz = f[8][i] / s0 - z * mv;
				// Normal equations [1 mx mz; mx sxx sxz; mz sxz szz] (a b c) = (mv svx svz), by Cramer's rule.
				const double det = sxx * szz - sxz * sxz - mx * (mx * szz - sxz * mz) + mz * (mx * sxz - sxx * mz);
				double fit = mv;
				if (Math::abs(det) > 1e-6) {
					fit = (mv * (sxx * szz - sxz * sxz) - mx * (svx * szz - sxz * svz) + mz * (svx * sxz - sxx * svz)) / det;
				}
				const float k = wgt[i] * (1.0f - CLAMP(face[i] * 1.5f, 0.0f, 1.0f));
				sea_sand[i] = MAX(Math::lerp(sea_sand[i], float(fit), k), 0.0f);
			}
		}
	}
	sea_nx = w;
	sea_nz = h;
	sea_origin = r.position;
	sea_cell = sc;
	sea_cover.resize(n);
	for (int i = 0; i < n; i++) {
		const real_t px = result_rect.position.x + (i % nx) * cell_size, pz = result_rect.position.y + (i / nx) * cell_size;
		// Loose sand where it lies 20 cm or more, and over the whole erg's floor between the dunes (sand sheets and
		// interdune flats), faded at the edge and off slopes past about 20 degrees (hills standing out of the sand).
		const double d = MIN(MIN(px - r.position.x, r.position.x + r.size.x - px), MIN(pz - r.position.y, r.position.y + r.size.y - pz));
		double k = CLAMP(d / edge, 0.0, 1.0);
		k = k * k * (3.0 - 2.0 * k);
		if (!sea_mask.is_empty()) {
			const int mx_i = CLAMP(int(Math::round((px - r.position.x) / sc)), 0, w - 1), mz_i = CLAMP(int(Math::round((pz - r.position.y) / sc)), 0, h - 1);
			k *= sea_mask[mz_i * w + mx_i];
		}
		const double gx = (_sample(heights, px + cell_size, pz) - _sample(heights, px - cell_size, pz)) / (2.0 * cell_size);
		const double gz = (_sample(heights, px, pz + cell_size) - _sample(heights, px, pz - cell_size)) / (2.0 * cell_size);
		const double flat = 1.0 - CLAMP((Math::sqrt(gx * gx + gz * gz) - 0.3) / 0.2, 0.0, 1.0);
		const bool wet = water_body.size() == uint32_t(n) && water_body[i] != 0;
		sea_cover[i] = wet ? 0.0f : MAX(CLAMP(_sea_sample(px, pz) / 0.2f, 0.0f, 1.0f), float(k * flat));
	}
	neb_dir = Vector2(TerrainDMath::cos(turn), TerrainDMath::sin(turn));
	_build_nebkhas();
	Ref<Image> geo = get_geology_image();
	if (geology_texture.is_valid() && geo.is_valid() && geology_texture->get_width() == nx && geology_texture->get_height() == ny) {
		geology_texture->update(geo);
	}
	last_sand_sea_max = mx;
	last_sand_sea_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	print_verbose(vformat("TerrainGenerator3D: sand sea on %dx%d at %.1f m, %d bands, highest %.1f m, %.0f ms.", w, h, sc, sea.band_count(), mx, last_sand_sea_msec));
}

/* Nebkhas (docs/ideas/dunes.md, "Nebkhas") */

namespace {
const real_t NEB_SPACING = 10.0; // m between candidate sites
const real_t NEB_BUCKET = 32.0;
const real_t NEB_REACH = 24.0; // m, the most a mound reaches from its plant (dome or tail)

uint32_t neb_hash(uint32_t p_a, uint32_t p_b, uint32_t p_c) {
	uint32_t h = p_a * 0x9E3779B1u ^ (p_b + 0x7F4A7C15u) * 0x85EBCA77u ^ (p_c + 0x165667B1u) * 0xC2B2AE3Du;
	h ^= h >> 15;
	h *= 0x2C1B3C6Du;
	h ^= h >> 12;
	h *= 0x297A2D39u;
	h ^= h >> 15;
	return h;
}

real_t neb_unit(uint32_t p_h) {
	return real_t(p_h) * real_t(1.0 / 4294967296.0);
}

// Smooth value noise 0..1 over unit cells.
real_t neb_patch(uint32_t p_k, real_t p_x, real_t p_z) {
	const real_t fx = Math::floor(p_x), fz = Math::floor(p_z);
	const int ix = int(fx), iz = int(fz);
	real_t tx = p_x - fx, tz = p_z - fz;
	tx = tx * tx * (3.0 - 2.0 * tx);
	tz = tz * tz * (3.0 - 2.0 * tz);
	auto v = [&](int a, int b) { return neb_unit(neb_hash(p_k ^ 0xA77Cu, uint32_t(a) * 73856093u, uint32_t(b) * 19349663u)); };
	return Math::lerp(Math::lerp(v(ix, iz), v(ix + 1, iz), tx), Math::lerp(v(ix, iz + 1), v(ix + 1, iz + 1), tx), tz);
}
} // namespace

// Nebkhas (coppice dunes): a shrub on thin, stable sand traps the blowing sand round itself into a dome and a tail
// in its lee (a shadow dune, Hesp 1981), 0.4 to 2 m high and a few metres across at most in hyper-arid fields and on
// erg margins (Tengberg 1995; Khalaf et al. 1995 for Kuwait: most under 1.5 m; Cheng et al. 2024 for the Tengger:
// means about 1.2 m, the largest 3.6 m). They need little sand supply and the
// plant to keep pace, so they lie where the sea's sand is thin (interdune flats and the thinning margin), on gentle
// ground and off water; none in the dunes' slip faces or on deep sand. Sites on a jittered 10 m lattice, each kept
// with a chance of 0.9 x suitability x nebkha_density, clustered in patches; height from a skewed draw (most small),
// the dome under the repose, a quarter wearing down, tails 0 to 5 heights long (Hesp's shadow dunes run out over a
// few plant heights; many field mounds are round).
void TerrainGenerator3D::_build_nebkhas() {
	nebkhas.clear();
	neb_buckets.clear();
	neb_bx = neb_bz = 0;
	if (nebkha_density <= 0.0 || sea_sand.is_empty() || sea_cover.size() != uint32_t(nx * ny)) {
		return;
	}
	const Rect2 r(sea_origin, Vector2((sea_nx - 1) * sea_cell, (sea_nz - 1) * sea_cell));
	const int cx = int(r.size.x / NEB_SPACING), cz = int(r.size.y / NEB_SPACING);
	const bool has_water = water_body.size() == uint32_t(nx * ny);
	for (int z = 0; z < cz; z++) {
		for (int x = 0; x < cx; x++) {
			const uint32_t k = uint32_t(seed) ^ 0x4E42u;
			const uint32_t id = uint32_t(z) * 65521u + uint32_t(x);
			const real_t keep = neb_unit(neb_hash(k, id, 0u));
			if (keep > real_t(0.6) * nebkha_density) {
				continue;
			}
			const Vector2 p(r.position.x + (x + 0.15 + 0.7 * neb_unit(neb_hash(k, id, 1u))) * NEB_SPACING, r.position.y + (z + 0.15 + 0.7 * neb_unit(neb_hash(k, id, 2u))) * NEB_SPACING);
			const float cover = _sample(sea_cover, p.x, p.y);
			if (cover < 0.6f) {
				continue;
			}
			if (has_water) {
				const int gi = CLAMP(int(Math::round((p.y - result_rect.position.y) / cell_size)), 0, ny - 1) * nx + CLAMP(int(Math::round((p.x - result_rect.position.x) / cell_size)), 0, nx - 1);
				if (water_body[gi] != 0) {
					continue;
				}
			}
			// Thin sand: full below 1 m, none past 3 m (the dunes themselves).
			const real_t sand = _sea_sample(p.x, p.y);
			real_t suit = 1.0 - Math::smoothstep(real_t(1.0), real_t(3.0), sand);
			// Gentle surface (the full ground with its sand) over 3 m: full under 5 degrees, none past 12. Not in a
			// gully or channel the grid does not hold (the full ground more than a metre off the grid's plus sand).
			const real_t e = 3.0;
			auto surf = [&](real_t px, real_t pz) { return get_height(Vector3(px, 0.0, pz)); };
			{
				const real_t ring = 0.25 * (surf(p.x + 8.0, p.y) + surf(p.x - 8.0, p.y) + surf(p.x, p.y + 8.0) + surf(p.x, p.y - 8.0));
				if (ring - surf(p.x, p.y) > 0.5) {
					continue;
				}
			}
			const real_t gx = (surf(p.x + e, p.y) - surf(p.x - e, p.y)) / (2.0 * e);
			const real_t gz = (surf(p.x, p.y + e) - surf(p.x, p.y - e)) / (2.0 * e);
			suit *= 1.0 - Math::smoothstep(real_t(0.09), real_t(0.21), Math::sqrt(gx * gx + gz * gz));
			// Fields cluster (Cheng et al. 2024: autocorrelated within some 30 m, round the shallow water): patches
			// from a value noise of about 60 m.
			suit *= Math::smoothstep(real_t(0.3), real_t(0.6), neb_patch(k, p.x / 60.0, p.y / 60.0));
			if (keep > real_t(0.9) * nebkha_density * suit) {
				continue;
			}
			const real_t u = neb_unit(neb_hash(k, id, 3u));
			Nebkha nb;
			nb.pos = p;
			// Heights skewed to the small, mean about 1.2 m, the rare largest 3.5 m (Tengger: means 1.1-1.2 m, most
			// 3.6 m). The dome at least 2.4 heights in radius so its steepest flank stays under the repose (about
			// 32 degrees; 28 on average in the field, Charbonneau et al. 2026); up to 8 m (some 200 m2).
			real_t hgt = 0.3 + 3.2 * TerrainDMath::pow(u, real_t(2.5));
			real_t rad = MAX(1.0 + 1.4 * hgt, 2.4 * hgt) * (1.0 + 0.3 * neb_unit(neb_hash(k, id, 4u)));
			// A quarter are wearing down (the shrub dying back): lower and spread wider.
			if (neb_unit(neb_hash(k, id, 6u)) < 0.25) {
				hgt *= 0.6;
				rad *= 1.3;
			}
			rad = MIN(rad, real_t(8.0));
			hgt = MIN(hgt, rad / 2.4);
			nb.height = float(hgt);
			nb.radius = float(rad);
			// Tails vary: field mounds are often round (length to width about 1), wind-tunnel ones 1.4; Hesp's
			// shadow dunes run several heights. 0 to 5 heights past the dome.
			nb.tail = float(MIN(rad + hgt * 5.0 * neb_unit(neb_hash(k, id, 5u)), NEB_REACH));
			nebkhas.push_back(nb);
		}
	}
	if (nebkhas.is_empty()) {
		return;
	}
	neb_origin = r.position - Vector2(NEB_REACH, NEB_REACH);
	neb_bx = int(Math::ceil((r.size.x + 2.0 * NEB_REACH) / NEB_BUCKET)) + 1;
	neb_bz = int(Math::ceil((r.size.y + 2.0 * NEB_REACH) / NEB_BUCKET)) + 1;
	neb_buckets.resize(neb_bx * neb_bz);
	for (uint32_t i = 0; i < nebkhas.size(); i++) {
		const Nebkha &nb = nebkhas[i];
		const real_t reach = MAX(real_t(nb.radius), real_t(nb.tail));
		const int bx0 = CLAMP(int((nb.pos.x - reach - neb_origin.x) / NEB_BUCKET), 0, neb_bx - 1);
		const int bx1 = CLAMP(int((nb.pos.x + reach - neb_origin.x) / NEB_BUCKET), 0, neb_bx - 1);
		const int bz0 = CLAMP(int((nb.pos.y - reach - neb_origin.y) / NEB_BUCKET), 0, neb_bz - 1);
		const int bz1 = CLAMP(int((nb.pos.y + reach - neb_origin.y) / NEB_BUCKET), 0, neb_bz - 1);
		for (int bz = bz0; bz <= bz1; bz++) {
			for (int bx = bx0; bx <= bx1; bx++) {
				neb_buckets[bz * neb_bx + bx].push_back(i);
			}
		}
	}
	print_verbose(vformat("TerrainGenerator3D: %d nebkhas.", int(nebkhas.size())));
}

// The mounds' sand at a point: a dome round the plant (upwind half, (1 - q)^1.5 of the height) and a tail in its lee
// narrowing and thinning to nothing at its end; overlapping mounds merge by their highest.
float TerrainGenerator3D::_nebkha_sample(real_t p_x, real_t p_z) const {
	if (neb_buckets.is_empty()) {
		return 0.0f;
	}
	const int bx = int(Math::floor((p_x - neb_origin.x) / NEB_BUCKET)), bz = int(Math::floor((p_z - neb_origin.y) / NEB_BUCKET));
	if (bx < 0 || bz < 0 || bx >= neb_bx || bz >= neb_bz) {
		return 0.0f;
	}
	float best = 0.0f;
	for (uint32_t i : neb_buckets[bz * neb_bx + bx]) {
		const Nebkha &nb = nebkhas[i];
		const real_t dx = p_x - nb.pos.x, dz = p_z - nb.pos.y;
		const real_t d = dx * neb_dir.x + dz * neb_dir.y; // along the wind, downwind positive
		const real_t c = -dx * neb_dir.y + dz * neb_dir.x;
		real_t hgt = 0.0;
		if (d <= 0.0) {
			const real_t q = (d * d + c * c) / (nb.radius * nb.radius);
			if (q < 1.0) {
				hgt = nb.height * TerrainDMath::pow(real_t(1.0 - q), real_t(1.5));
			}
		} else if (d < nb.tail) {
			// Along the tail the crest falls from the dome's top to nothing, convex near the plant (the sand drifts on
			// level in the lee before thinning out); the width narrows from the dome's to a third of it.
			const real_t t = d / nb.tail;
			const real_t crest = nb.height * (1.0 - t * t * (3.0 - 2.0 * t));
			const real_t half = nb.radius * (1.0 - 0.67 * t);
			const real_t a = c / half;
			if (a * a < 1.0) {
				// Near the plant the dome's round shape takes over (the tail starts at its full width).
				const real_t q = (d * d + c * c) / (nb.radius * nb.radius);
				const real_t dome = q < 1.0 ? nb.height * TerrainDMath::pow(real_t(1.0 - q), real_t(1.5)) : 0.0;
				hgt = MAX(dome, crest * TerrainDMath::pow(real_t(1.0 - a * a), real_t(1.5)));
			}
		}
		best = MAX(best, float(hgt));
	}
	return best;
}

/* Solifluction lobes (docs/ideas/ground-detail.md, "Stony cold slopes and solifluction lobes") */

namespace {
const real_t LOBE_SPACING = 14.0; // m between candidate sites
const real_t LOBE_BUCKET = 32.0;
} // namespace

// Solifluction lobes: on cold, wet soil slopes the thawing active layer creeps downslope (frost creep and gelifluction)
// and piles into tongues, each a tread that thickens downslope to a steep front (Matsuoka 2001, Earth-Science Reviews
// 55: slopes of about 5 to 20 degrees, risers 0.2 to 1.5 m, lobes some metres to tens of metres across; Benedict 1970
// for the Front Range). The climate is the generator's climate_recipe (mean annual air under about +2 C after the lapse,
// 300 mm a year and up: as RockField3D's frost gates read the weather's); open soil only (no rock, talus, sand or
// water). Sites on a jittered 14 m lattice kept with a chance of 0.9 x suitability x solifluction_lobes, clustered in
// patches of about 90 m, so the lobes run in trains and overlap (merged by the highest). Each lobe: a front riser of
// 0.25 to 1.2 m (most low), its plan a tongue whose middle runs ahead of its sides, 6 to 17 m wide, the tread behind it
// 0.8 to 2 widths long; the riser stands at about 38 degrees from the level (steeper on the steeper slopes' risers
// would overhang the next tread). Stone-banked fronts are RockField3D's (frost_rubble reads get_solifluction_at).
void TerrainGenerator3D::_build_lobes() {
	lobes.clear();
	lobe_buckets.clear();
	lobe_bx = lobe_bz = 0;
	if (solifluction_lobes <= 0.0 || climate_recipe.is_null() || heights.size() != uint32_t(nx * ny)) {
		return;
	}
	const float maat0 = 0.5f * (climate_recipe->get_temperature_january() + climate_recipe->get_temperature_july());
	const float lapse = 0.5f * (climate_recipe->get_lapse_rate_january() + climate_recipe->get_lapse_rate_july());
	const float reference = climate_recipe->get_reference_height();
	const float wet = Math::smoothstep(250.0f, 500.0f, climate_recipe->get_precipitation());
	if (wet <= 0.0f) {
		return;
	}
	float top = -1.0e9f;
	for (uint32_t i = 0; i < heights.size(); i++) {
		top = MAX(top, float(heights[i]));
	}
	if (maat0 - lapse * (top - reference) / 1000.0f >= 2.0f) {
		return; // nowhere cold enough
	}
	const Rect2 r = result_rect.grow(-8.0);
	if (r.size.x <= 0.0 || r.size.y <= 0.0) {
		return;
	}
	const int cx = int(r.size.x / LOBE_SPACING), cz = int(r.size.y / LOBE_SPACING);
	const bool has_water = water_body.size() == uint32_t(nx * ny);
	const uint32_t k = uint32_t(seed) ^ 0x501Fu;
	for (int z = 0; z < cz; z++) {
		for (int x = 0; x < cx; x++) {
			const uint32_t id = uint32_t(z) * 65521u + uint32_t(x);
			const real_t keep = neb_unit(neb_hash(k, id, 0u));
			if (keep > real_t(0.9) * solifluction_lobes) {
				continue;
			}
			const Vector2 p(r.position.x + (x + 0.15 + 0.7 * neb_unit(neb_hash(k, id, 1u))) * LOBE_SPACING, r.position.y + (z + 0.15 + 0.7 * neb_unit(neb_hash(k, id, 2u))) * LOBE_SPACING);
			const float maat = maat0 - lapse * (_sample(heights, p.x, p.y) - reference) / 1000.0f;
			const float cold = 1.0f - Math::smoothstep(-1.0f, 2.0f, maat);
			if (cold <= 0.0f) {
				continue;
			}
			if (has_water) {
				const int gi = CLAMP(int(Math::round((p.y - result_rect.position.y) / cell_size)), 0, ny - 1) * nx + CLAMP(int(Math::round((p.x - result_rect.position.x) / cell_size)), 0, nx - 1);
				if (water_body[gi] != 0) {
					continue;
				}
			}
			const Vector3 at(p.x, 0.0, p.y);
			const real_t h = get_height(at);
			if (has_sea && h < sea_level + 2.5) {
				continue;
			}
			// The hillside over 4 m: about 5 to 20 degrees (full from 7 to 18).
			const real_t e = 4.0;
			const real_t gx = (get_height(Vector3(p.x + e, 0.0, p.y)) - get_height(Vector3(p.x - e, 0.0, p.y))) / (2.0 * e);
			const real_t gz = (get_height(Vector3(p.x, 0.0, p.y + e)) - get_height(Vector3(p.x, 0.0, p.y - e))) / (2.0 * e);
			const real_t steep = Math::sqrt(gx * gx + gz * gz);
			real_t suit = cold * wet * Math::smoothstep(real_t(0.08), real_t(0.12), steep) * (1.0 - Math::smoothstep(real_t(0.33), real_t(0.38), steep));
			if (suit <= 0.0) {
				continue;
			}
			const Vector3 at_h(p.x, h, p.y);
			suit *= 1.0 - Math::smoothstep(real_t(0.4), real_t(0.7), get_rock_exposure(at_h));
			suit *= 1.0 - Math::smoothstep(real_t(0.1), real_t(0.3), get_talus(at_h));
			if (suit <= 0.0 || get_sand_depth_at(at_h) > 0.05 || get_water_depth(at_h) > 0.03) {
				continue;
			}
			suit *= Math::smoothstep(real_t(0.3), real_t(0.6), neb_patch(k, p.x / 90.0, p.y / 90.0));
			if (keep > real_t(0.9) * solifluction_lobes * suit) {
				continue;
			}
			Lobe lb;
			lb.pos = p;
			lb.fall = Vector2(-gx, -gz) / steep;
			const real_t u = neb_unit(neb_hash(k, id, 3u));
			lb.height = float(0.25 + 0.95 * TerrainDMath::pow(u, real_t(1.8)));
			lb.half = float(0.5 * (4.0 + 9.0 * lb.height + 4.0 * neb_unit(neb_hash(k, id, 4u))));
			lb.length = float(2.0 * lb.half * (0.8 + 1.2 * neb_unit(neb_hash(k, id, 5u))));
			lb.bulge = float(lb.half * (0.25 + 0.3 * neb_unit(neb_hash(k, id, 6u))));
			// The riser's run: a smoothstep's steepest is 1.5 x height / run over the hillside's own slope, about
			// 38 degrees from the level (tan 0.78), never steeper than 60 degrees over the ground.
			lb.run = float(1.5 * lb.height / MAX(0.78 - steep, 0.35));
			lobes.push_back(lb);
		}
	}
	if (lobes.is_empty()) {
		return;
	}
	real_t reach = 0.0;
	for (const Lobe &lb : lobes) {
		reach = MAX(reach, real_t(MAX(lb.length + lb.bulge, MAX(1.1f * lb.half, lb.run))));
	}
	lobe_origin = r.position - Vector2(reach, reach);
	lobe_bx = int(Math::ceil((r.size.x + 2.0 * reach) / LOBE_BUCKET)) + 1;
	lobe_bz = int(Math::ceil((r.size.y + 2.0 * reach) / LOBE_BUCKET)) + 1;
	lobe_buckets.resize(lobe_bx * lobe_bz);
	for (uint32_t i = 0; i < lobes.size(); i++) {
		const Lobe &lb = lobes[i];
		const real_t rr = MAX(lb.length + lb.bulge, MAX(1.1f * lb.half, lb.run));
		const int bx0 = CLAMP(int((lb.pos.x - rr - lobe_origin.x) / LOBE_BUCKET), 0, lobe_bx - 1);
		const int bx1 = CLAMP(int((lb.pos.x + rr - lobe_origin.x) / LOBE_BUCKET), 0, lobe_bx - 1);
		const int bz0 = CLAMP(int((lb.pos.y - rr - lobe_origin.y) / LOBE_BUCKET), 0, lobe_bz - 1);
		const int bz1 = CLAMP(int((lb.pos.y + rr - lobe_origin.y) / LOBE_BUCKET), 0, lobe_bz - 1);
		for (int bz = bz0; bz <= bz1; bz++) {
			for (int bx = bx0; bx <= bx1; bx++) {
				lobe_buckets[bz * lobe_bx + bx].push_back(i);
			}
		}
	}
	print_verbose(vformat("TerrainGenerator3D: %d solifluction lobes.", int(lobes.size())));
}

// The lobes at a point: x the thickness they add (the tread rising from nothing at its back to the front's height,
// the riser falling over its run, the sides falling off over the outer fifth of the half width), y the front (the
// riser with its crest and toe, a few decimetres each side), z the tread behind it; overlapping lobes by the highest.
Vector3 TerrainGenerator3D::_lobe_sample(real_t p_x, real_t p_z) const {
	if (lobe_buckets.is_empty()) {
		return Vector3();
	}
	const int bx = int(Math::floor((p_x - lobe_origin.x) / LOBE_BUCKET)), bz = int(Math::floor((p_z - lobe_origin.y) / LOBE_BUCKET));
	if (bx < 0 || bz < 0 || bx >= lobe_bx || bz >= lobe_bz) {
		return Vector3();
	}
	real_t best = 0.0, front = 0.0, tread = 0.0;
	for (uint32_t i : lobe_buckets[bz * lobe_bx + bx]) {
		const Lobe &lb = lobes[i];
		const real_t dx = p_x - lb.pos.x, dz = p_z - lb.pos.y;
		const real_t a = Math::abs(-dx * lb.fall.y + dz * lb.fall.x) / lb.half;
		if (a >= 1.1) {
			continue;
		}
		// Past the front (positive) along the fall line; the front's sides lag behind its middle.
		const real_t am = MIN(a, real_t(1.0));
		const real_t q = dx * lb.fall.x + dz * lb.fall.y + lb.bulge * am * am;
		if (q > lb.run + 0.4 || q < -lb.length) {
			continue;
		}
		const real_t side = 1.0 - Math::smoothstep(real_t(0.8), real_t(1.1), a);
		const real_t along = q <= 0.0 ? Math::smoothstep(real_t(-lb.length), real_t(-0.25 * lb.length), q) : 1.0 - Math::smoothstep(real_t(0.0), real_t(lb.run), q);
		const real_t t = lb.height * side * along;
		best = MAX(best, t);
		const real_t f = side * Math::smoothstep(real_t(-0.6), real_t(-0.2), q) * (1.0 - Math::smoothstep(real_t(lb.run), real_t(lb.run + 0.4), q));
		front = MAX(front, f);
		tread = MAX(tread, side * Math::smoothstep(real_t(-lb.length), real_t(-0.6 * lb.length), q) * (1.0 - Math::smoothstep(real_t(-0.6), real_t(-0.2), q)));
	}
	return Vector3(best, front, MIN(tread, 1.0 - front));
}

/* Oases (docs/ideas/dunes.md, "Oases") */

// Springs where a confined aquifer reaches the sand sea's floor (Siwa, Farafra, the Great Artesian Basin's mound
// springs): the lowest interdune floors, where the sand is thin and the ground lies well under its surroundings.
// Sites on a 48 m lattice over the sea scored by how far the floor lies under the ground 120 m round, the deepest
// oasis_count kept at least 400 m apart. The still water stands 0.6 m under the lowest ground at the site.
void TerrainGenerator3D::_place_springs() {
	springs_found.clear();
	oases.clear();
	if (oasis_count <= 0 || sea_sand.is_empty() || sea_cover.size() != uint32_t(nx * ny)) {
		return;
	}
	const Rect2 r(sea_origin, Vector2((sea_nx - 1) * sea_cell, (sea_nz - 1) * sea_cell));
	const real_t lattice = 48.0;
	const bool has_water = water_body.size() == uint32_t(nx * ny);
	struct Site {
		Vector2 p;
		real_t depth;
	};
	LocalVector<Site> sites;
	auto surf = [&](real_t px, real_t pz) { return real_t(_sample(heights, px, pz)) + real_t(_sea_sample(px, pz)); };
	for (real_t z = r.position.y + 150.0; z < r.position.y + r.size.y - 150.0; z += lattice) {
		for (real_t x = r.position.x + 150.0; x < r.position.x + r.size.x - 150.0; x += lattice) {
			const Vector2 p(x, z);
			if (_sea_sample(x, z) > 0.6f || _sample(sea_cover, x, z) < 0.6f) {
				continue;
			}
			if (has_water) {
				const int gi = CLAMP(int(Math::round((z - result_rect.position.y) / cell_size)), 0, ny - 1) * nx + CLAMP(int(Math::round((x - result_rect.position.x) / cell_size)), 0, nx - 1);
				if (water_body[gi] != 0) {
					continue;
				}
			}
			const real_t h0 = surf(x, z);
			real_t ring = 0.0;
			for (int k = 0; k < 8; k++) {
				const real_t a = Math::TAU * k / 8.0;
				ring += surf(x + 120.0 * TerrainDMath::cos(a), z + 120.0 * TerrainDMath::sin(a));
			}
			const real_t depth = ring / 8.0 - h0;
			if (depth > 1.0) {
				sites.push_back({ p, depth });
			}
		}
	}
	std::sort(sites.ptr(), sites.ptr() + sites.size(), [](const Site &a, const Site &b) { return a.depth > b.depth || (a.depth == b.depth && (a.p.x < b.p.x || (a.p.x == b.p.x && a.p.y < b.p.y))); });
	for (const Site &st : sites) {
		bool near = false;
		for (const Vector4 &q : springs_found) {
			near = near || Vector2(q.x, q.z).distance_to(st.p) < 400.0;
		}
		if (near) {
			continue;
		}
		real_t low = get_height(Vector3(st.p.x, 0.0, st.p.y));
		for (int k = 0; k < 6; k++) {
			const real_t a = Math::TAU * k / 6.0;
			low = MIN(low, get_height(Vector3(st.p.x + 6.0 * TerrainDMath::cos(a), 0.0, st.p.y + 6.0 * TerrainDMath::sin(a))));
		}
		springs_found.push_back(Vector4(st.p.x, low - 0.6, st.p.y, 0.0));
		if (int(springs_found.size()) >= oasis_count) {
			break;
		}
	}
}

PackedVector4Array TerrainGenerator3D::get_springs() const {
	PackedVector4Array out;
	for (const Vector4 &q : springs_found) {
		out.push_back(q);
	}
	return out;
}

// The hollows, carved to the pools that oasis_springs (an OasisSprings3D taking its springs from get_springs())
// sizes: it is rebuilt, and each pool's outline is matched to the nearest spring. Returns true when any was carved.
bool TerrainGenerator3D::carve_oases() {
	_carve_oases();
	return !oases.is_empty();
}

void TerrainGenerator3D::_carve_oases() {
	oases.clear();
	if (springs_found.is_empty() || oasis_springs.is_empty() || !is_inside_tree()) {
		return;
	}
	Node *node = get_node_or_null(oasis_springs);
	if (!node || !node->has_method(SNAME("get_outline")) || !node->has_method(SNAME("rebuild"))) {
		return;
	}
	node->call(SNAME("rebuild"));
	// The pools are sized before their level is known to hold: each spring's level is set again to just under the
	// lowest ground round its outline (a little outside it), so the water cannot stand over the dunes' floor
	// past the shore, and the pools are built once more at that level.
	{
		const int count0 = int(node->call(SNAME("get_pool_count")));
		bool moved = false;
		for (int i = 0; i < count0; i++) {
			const PackedVector2Array outline = node->call(SNAME("get_outline"), i);
			if (outline.size() < 8) {
				continue;
			}
			Vector2 c;
			for (const Vector2 &q : outline) {
				c += q;
			}
			c /= real_t(outline.size());
			int best = -1;
			real_t best_d = 50.0;
			for (uint32_t k = 0; k < springs_found.size(); k++) {
				const real_t d = Vector2(springs_found[k].x, springs_found[k].z).distance_to(c);
				if (d < best_d) {
					best_d = d;
					best = int(k);
				}
			}
			if (best < 0) {
				continue;
			}
			real_t low = springs_found[best].y + 0.6;
			for (int k = 0; k < outline.size(); k += 4) {
				const Vector2 q = c + (outline[k] - c) * 1.1;
				low = MIN(low, get_height(Vector3(q.x, 0.0, q.y)));
			}
			if (low - 0.15 < springs_found[best].y) {
				springs_found[best].y = low - 0.15;
				moved = true;
			}
		}
		if (moved) {
			node->call(SNAME("rebuild"));
		}
	}
	const int count = int(node->call(SNAME("get_pool_count")));
	for (int i = 0; i < count; i++) {
		const PackedVector2Array outline = node->call(SNAME("get_outline"), i);
		if (outline.size() < 8) {
			continue;
		}
		Vector2 c;
		for (const Vector2 &q : outline) {
			c += q;
		}
		c /= real_t(outline.size());
		int best = -1;
		real_t best_d = 50.0;
		for (uint32_t k = 0; k < springs_found.size(); k++) {
			const real_t d = Vector2(springs_found[k].x, springs_found[k].z).distance_to(c);
			if (d < best_d) {
				best_d = d;
				best = int(k);
			}
		}
		if (best < 0) {
			continue;
		}
		Oasis o;
		o.centre = c;
		o.level = springs_found[best].y;
		o.seed = uint32_t(seed) * 0x9E3779B1u + uint32_t(best) * 0x85EBCA77u;
		// The outline's radius at even angles (it is a disc broken by harmonics: one radius each way).
		float rmax = 0.0f;
		for (int a = 0; a < 128; a++) {
			const real_t ang = Math::TAU * a / 128.0;
			const Vector2 dir(TerrainDMath::cos(ang), TerrainDMath::sin(ang));
			real_t rr = 0.0;
			for (const Vector2 &q : outline) {
				const Vector2 v = q - c;
				const real_t along = v.dot(dir);
				if (along > 0.0 && Math::abs(v.cross(dir)) < along * TerrainDMath::tan(Math::TAU / 128.0)) {
					rr = MAX(rr, v.length());
				}
			}
			o.radius[a] = float(rr > 0.0 ? rr : 1.0);
			rmax = MAX(rmax, o.radius[a]);
		}
		for (int a = 0; a < 128; a++) {
			if (o.radius[a] <= 1.0f) {
				o.radius[a] = 0.5f * (o.radius[(a + 127) % 128] + o.radius[(a + 1) % 128]);
			}
		}
		// The bank's outline: the pool's, averaged over some 35 degrees round it (a raised-cosine window).
		for (int a = 0; a < 128; a++) {
			real_t sum = 0.0, wsum = 0.0;
			for (int k = -6; k <= 6; k++) {
				const real_t w = 1.0 + TerrainDMath::cos(Math::PI * k / 7.0);
				sum += w * o.radius[(a + k + 128) % 128];
				wsum += w;
			}
			o.bank[a] = float(sum / wsum);
		}
		// Seepage runnels: a handful at uneven angles, most dying out part way down the bed; only 2 to 4 reach
		// the middle, where the spring's water collects.
		{
			uint32_t h = o.seed ^ 0x2545F491u;
			const auto rnd = [&h]() {
				h = hash_murmur3_one_32(h);
				return real_t(h) / real_t(4294967295.0);
			};
			const int n = 4 + int(rnd() * 6.0);
			const int deep = 2 + int(rnd() * 3.0);
			const real_t a0 = rnd() * Math::TAU;
			for (int k = 0; k < n; k++) {
				const real_t ang = a0 + Math::TAU * (k + 0.5 * (rnd() - 0.5) * 1.6) / n;
				const real_t inner = k < deep ? 0.05 + 0.1 * rnd() : 0.35 + 0.4 * rnd();
				const real_t draw_1 = rnd();
				const real_t draw_2 = rnd();
				o.runnels.push_back(Vector4(Math::fposmod(ang, real_t(Math::TAU)), inner, 0.5 + 0.9 * draw_2, 0.1 + 0.15 * draw_1));
			}
		}
		// How far the rim's slope runs before it meets the dunes round it.
		real_t top = o.level;
		for (int k = 0; k < 16; k++) {
			const real_t ang = Math::TAU * k / 16.0;
			top = MAX(top, get_height(Vector3(c.x + (rmax + 30.0) * TerrainDMath::cos(ang), 0.0, c.y + (rmax + 30.0) * TerrainDMath::sin(ang))));
		}
		if (node->has_method(SNAME("get_vents"))) {
			o.vents = node->call(SNAME("get_vents"), i);
		}
		o.reach = float(MIN(0.92 * rmax + 3.0 + MAX(top - o.level - 0.36, real_t(0.0)) / 0.45 + 2.0, 0.92 * rmax + 150.0));
		oases.push_back(o);
	}
}

// The ground round and under a pool: inside 0.92 of its outline a bed falling to some 2.4 m (less for small
// pools) with lumps and runnels running down to the middle, meeting the still water at 0.92 of the outline so the
// outline itself lies under a thin film of water; past it a beach rising gently (7 degrees) for 3 m, then a
// steeper bank (24 degrees) until it meets the dunes. The hollow only lowers the ground outside the shore.
float TerrainGenerator3D::_oasis_height(real_t p_x, real_t p_z, float p_ground) const {
	float g = p_ground;
	for (const Oasis &o : oases) {
		const real_t dx = p_x - o.centre.x, dz = p_z - o.centre.y;
		const real_t d2 = dx * dx + dz * dz;
		if (d2 > real_t(o.reach) * real_t(o.reach)) {
			continue;
		}
		const real_t dist = Math::sqrt(d2);
		const real_t ang = Math::fposmod(TerrainDMath::atan2(dz, dx), real_t(Math::TAU));
		const real_t t = ang / Math::TAU * 128.0;
		const int i0 = int(t) % 128, i1 = (i0 + 1) % 128;
		const real_t rad = Math::lerp(real_t(o.radius[i0]), real_t(o.radius[i1]), t - Math::floor(t));
		const real_t shore = 0.92 * rad;
		if (dist <= shore) {
			const real_t d = dist / MAX(shore, real_t(0.1));
			const real_t bowl = TerrainDMath::pow(real_t(MAX(1.0 - d * d, 0.0)), real_t(1.2));
			const real_t depth = MIN(real_t(2.4), real_t(0.6) + real_t(0.35) * rad);
			const real_t lumps = (neb_patch(o.seed, p_x / 1.6, p_z / 1.6) - 0.5) * 0.4 + (neb_patch(o.seed + 1u, p_x / 0.7, p_z / 0.7) - 0.5) * 0.15;
			// Runnels: each a groove whose line wanders sideways with distance (low-frequency noise, a couple of
			// metres), narrowing and fading out at its inner end, so they read as seepage channels, not spokes.
			real_t runnel = 0.0;
			for (uint32_t k = 0; k < o.runnels.size(); k++) {
				const Vector4 &r = o.runnels[k];
				if (d < r.y) {
					continue;
				}
				const real_t wander = (neb_patch(o.seed + 3u + k, real_t(k) * 7.3, dist / 6.0) - 0.5) * 5.0 + (neb_patch(o.seed + 40u + k, real_t(k) * 3.1, dist / 2.2) - 0.5) * 1.2;
				const real_t da = Math::fposmod(ang - r.x + real_t(Math::PI), real_t(Math::TAU)) - real_t(Math::PI);
				const real_t lat = da * MAX(dist, real_t(0.5)) - wander;
				const real_t along = Math::smoothstep(real_t(r.y), real_t(r.y) + real_t(0.2), d) * (1.0 - Math::smoothstep(real_t(0.85), real_t(1.0), d));
				const real_t w = r.z * (0.5 + 0.5 * d);
				runnel = MIN(runnel, -real_t(r.w) * along * TerrainDMath::exp(-(lat * lat) / (w * w)));
			}
			g = float(o.level - depth * bowl + (lumps + runnel) * Math::sqrt(bowl));
			// A pit some 0.35 m deep and 0.7 m across under each vent: the throat the boil's sand is thrown from.
			for (const Vector3 &v : o.vents) {
				const real_t q = (Vector2(p_x, p_z).distance_squared_to(Vector2(v.x, v.z))) / (0.7 * 0.7);
				if (q < 1.0) {
					g -= float(0.35 * (1.0 - q) * (1.0 - q));
				}
			}
		} else {
			// Past the shore the contours ease from the pool's outline to its smoothed one over 6 m, with a little
			// lumpy noise, so the bank carries no rays from the outline's corners.
			const real_t bank = Math::lerp(real_t(o.bank[i0]), real_t(o.bank[i1]), t - Math::floor(t));
			const real_t ease = Math::smoothstep(real_t(0.0), real_t(6.0), dist - shore);
			real_t rim = dist - 0.92 * Math::lerp(rad, bank, ease) + (neb_patch(o.seed + 5u, p_x / 4.0, p_z / 4.0) - 0.5) * 0.8 * ease;
			rim = MAX(rim, real_t(0.5) * (dist - shore));
			g = MIN(g, float(o.level + 0.12 * CLAMP(rim, real_t(0.0), real_t(3.0)) + 0.45 * MAX(rim - 3.0, real_t(0.0))));
		}
	}
	return g;
}

PackedVector4Array TerrainGenerator3D::get_nebkhas(const Rect2 &p_rect) const {
	PackedVector4Array out;
	for (const Nebkha &nb : nebkhas) {
		if (p_rect.has_point(nb.pos)) {
			out.push_back(Vector4(nb.pos.x, get_height(Vector3(nb.pos.x, 0.0, nb.pos.y)), nb.pos.y, nb.height));
		}
	}
	return out;
}

Rect2 TerrainGenerator3D::get_dune_rect() const {
	if (dune_sand.is_empty()) {
		return Rect2();
	}
	return Rect2(dune_origin, Vector2(dune_nx - 1, dune_nz - 1) * dune_grid_cell);
}

// One tile: its core plus an apron on every side, eroded on its own (seeded by its index) so the result does not
// depend on threads or on the other tiles.
void TerrainGenerator3D::_erode_tile(void *p_job, uint32_t p_tile) {
	TileJob *job = static_cast<TileJob *>(p_job);
	job->gen->_erode_tile_raw(int(p_tile) % job->tiles_x, int(p_tile) / job->tiles_x, (*job->results)[p_tile]);
}

// One tile's raw result (core plus apron): per node delta, flow, deposit and input, interleaved by 4.
void TerrainGenerator3D::_erode_tile_raw(int p_tx, int p_tz, LocalVector<float> &r_out) const {
	const TerrainGenerator3D *gen = this;
	const int tx = p_tx;
	const int tz = p_tz;
	const int x0 = MAX(tx * tile_core - tile_apron, 0);
	const int z0 = MAX(tz * tile_core - tile_apron, 0);
	const int x1 = MIN((tx + 1) * tile_core + tile_apron, gen->tile_nx - 1);
	const int z1 = MIN((tz + 1) * tile_core + tile_apron, gen->tile_nz - 1);
	TerrainHydraulic::Params hp;
	hp.nx = x1 - x0 + 1;
	hp.ny = z1 - z0 + 1;
	hp.dx = gen->tile_cell;
	hp.seed = TerrainHydraulic::hash(uint32_t(gen->seed) * 0x9E3779B9u ^ (uint32_t(tx) * 0x85EBCA6Bu + uint32_t(tz) * 0xC2B2AE35u));
	hp.droplets_per_cell = gen->tile_erosion_droplets;
	hp.max_depth = gen->tile_erosion_max_depth;
	hp.rock_hardness = gen->tile_erosion_rock_hardness;
	hp.repose = TerrainDMath::tan(Math::deg_to_rad(double(gen->talus_angle)));
	const int n = hp.nx * hp.ny;
	std::vector<float> in(n), cover(n), out(n), flow(n), dep(n);
	for (int z = 0; z < hp.ny; z++) {
		for (int x = 0; x < hp.nx; x++) {
			const real_t wx = gen->result_rect.position.x + (x0 + x) * gen->tile_cell;
			const real_t wz = gen->result_rect.position.y + (z0 + z) * gen->tile_cell;
			in[z * hp.nx + x] = gen->_ground_detail(wx, wz);
			cover[z * hp.nx + x] = MAX(gen->_sample(gen->soil, wx, wz), 0.0f) + MAX(gen->_sample(gen->talus, wx, wz), 0.0f);
		}
	}
	// The tile's eroded ground, from the world cache when these inputs ran before (world_cache.h).
	WorldCacheKey key("erosion");
	hp.hash_into([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
	key.array(in.data(), in.size());
	key.array(cover.data(), cover.size());
	const String name = key.finish();
	std::vector<float> packed(size_t(n) * 3);
	if (WorldCache::load("erosion", name, reinterpret_cast<uint8_t *>(packed.data()), sizeof(float) * packed.size())) {
		memcpy(out.data(), packed.data(), sizeof(float) * n);
		memcpy(flow.data(), packed.data() + n, sizeof(float) * n);
		memcpy(dep.data(), packed.data() + 2 * n, sizeof(float) * n);
	} else {
		TerrainHydraulic::run(hp, in.data(), cover.data(), out.data(), flow.data(), dep.data());
		memcpy(packed.data(), out.data(), sizeof(float) * n);
		memcpy(packed.data() + n, flow.data(), sizeof(float) * n);
		memcpy(packed.data() + 2 * n, dep.data(), sizeof(float) * n);
		WorldCache::store("erosion", name, reinterpret_cast<const uint8_t *>(packed.data()), sizeof(float) * packed.size());
	}
	// On an imported map the droplets add only what the map cannot hold (see _ground_detail): their cut less its
	// average over a box one import band wide (twice, near Gaussian), so the measured relief keeps its own gullies.
	// And no more of it than the relief's own spectrum carries on: topography is close to a fractal with profile power
	// falling as wavenumber^-2 (Turcotte 1997, Fractals and Chaos in Geology and Geophysics, ch. 7), so each octave's
	// amplitude is 1/sqrt(2) of the next coarser one's and all the octaves under the band together come to about the
	// map's own amplitude in the octave just above it. The droplets on a 2 m grid cut rills metres deep into every
	// wall of an imported range (2.5 m rms against the map's 0.9 m in the octave above): a comb of parallel ribs.
	const real_t import_band = gen->_import_band();
	if (import_band > 0.0) {
		// Box radius one band (a box two bands wide, twice): it holds the band's own wavelength back, so what is left
		// is the finer part.
		const int rad = int(Math::round(import_band / gen->tile_cell));
		if (rad >= 2) {
			auto blur = [&](const std::vector<float> &p_src, int p_rad) {
				std::vector<float> low = p_src, tmp(n);
				for (int pass = 0; pass < 2; pass++) {
					for (int z = 0; z < hp.ny; z++) {
						for (int x = 0; x < hp.nx; x++) {
							double s = 0.0;
							int c = 0;
							for (int k = MAX(x - p_rad, 0); k <= MIN(x + p_rad, hp.nx - 1); k++, c++) {
								s += low[z * hp.nx + k];
							}
							tmp[z * hp.nx + x] = float(s / c);
						}
					}
					for (int z = 0; z < hp.ny; z++) {
						for (int x = 0; x < hp.nx; x++) {
							double s = 0.0;
							int c = 0;
							for (int k = MAX(z - p_rad, 0); k <= MIN(z + p_rad, hp.ny - 1); k++, c++) {
								s += tmp[k * hp.nx + x];
							}
							low[z * hp.nx + x] = float(s / c);
						}
					}
				}
				return low;
			};
			std::vector<float> d(n);
			for (int i = 0; i < n; i++) {
				d[i] = out[i] - in[i];
			}
			const std::vector<float> d_low = blur(d, rad);
			const std::vector<float> in_1 = blur(in, rad / 2);
			const std::vector<float> in_2 = blur(in, rad);
			// Both energies over a neighbourhood a few bands across, so a quiet slope beside a rough one keeps its own.
			std::vector<float> cut2(n), map2(n);
			for (int i = 0; i < n; i++) {
				d[i] -= d_low[i];
				cut2[i] = d[i] * d[i];
				map2[i] = (in_1[i] - in_2[i]) * (in_1[i] - in_2[i]);
			}
			cut2 = blur(cut2, 2 * rad);
			map2 = blur(map2, 2 * rad);
			for (int i = 0; i < n; i++) {
				const double k = cut2[i] > 1e-12f ? MIN(1.0, Math::sqrt(double(map2[i]) / double(cut2[i]))) : 1.0;
				out[i] = in[i] + float(k * d[i]);
			}
		}
	}
	LocalVector<float> &r = r_out;
	r.resize(n * 4);
	for (int i = 0; i < n; i++) {
		r[i * 4 + 0] = out[i] - in[i];
		r[i * 4 + 1] = flow[i];
		r[i * 4 + 2] = dep[i];
		r[i * 4 + 3] = in[i];
	}
}

// Stage 4: overlapping tiles (core plus apron), each eroded on its own, blended with weights that are 1 over the
// core and fall smoothly to 0 halfway out into the apron, so neighbours cross-fade and droplets leaving a tile's
// edge (which cut it short) never show.
void TerrainGenerator3D::_erode_tiles() {
	tile_delta.clear();
	tile_input.clear();
	tile_flow.clear();
	tile_deposit.clear();
	{
		MutexLock lock(tile_pool_lock);
		tile_raws.clear();
		tile_blocks.clear();
	}
	tile_lazy = false;
	tile_lazy_id++;
	if (!tile_erosion_enabled || nx < 2) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	tile_cell = tile_erosion_spacing;
	tile_nx = int(Math::floor((nx - 1) * result_cell / tile_cell)) + 1;
	tile_nz = int(Math::floor((ny - 1) * result_cell / tile_cell)) + 1;
	const int core = MAX(int(Math::round(tile_erosion_tile_size / tile_cell)), 8);
	const int apron = MAX(int(Math::round(tile_erosion_apron / tile_cell)), 2);
	const int tiles_x = (tile_nx - 1 + core - 1) / core;
	const int tiles_z = (tile_nz - 1 + core - 1) / core;
	tile_core = core;
	tile_apron = apron;
	tile_tiles_x = tiles_x;
	tile_tiles_z = tiles_z;
	if (tile_nx > tile_erosion_on_demand_side || tile_nz > tile_erosion_on_demand_side) {
		tile_lazy = true; // eroded where read (_tile_sample)
		print_verbose(vformat("TerrainGenerator3D: droplet tiles on demand (%d x %d nodes, %d x %d tiles).", tile_nx, tile_nz, tiles_x, tiles_z));
		last_tile_erosion_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
		return;
	}
	// The whole blended pass from the world cache, keyed by the stored properties and the result so far (as the
	// falls): each tile's own piece is keyed by its input ground, which costs a _ground_detail read of every node
	// (most of a warm launch's generate) before the piece can be found.
	String tiles_key;
	const size_t tiles_n = size_t(tile_nx) * size_t(tile_nz);
	if (cache_stages && WorldCache::is_enabled()) {
		WorldCacheKey key("erosion_tiles");
		if (key.object(this)) {
			hash_result([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
			const int32_t dims[] = { tile_nx, tile_nz, core, apron, 1 };
			key.bytes(dims, sizeof(dims));
			key.value(double(tile_cell));
			tiles_key = key.finish();
			LocalVector<float> packed;
			packed.resize(tiles_n * 4);
			if (WorldCache::load("erosion_tiles", tiles_key, reinterpret_cast<uint8_t *>(packed.ptr()), sizeof(float) * packed.size())) {
				tile_delta.resize(tiles_n);
				tile_flow.resize(tiles_n);
				tile_deposit.resize(tiles_n);
				tile_input.resize(tiles_n);
				memcpy(tile_delta.ptr(), packed.ptr(), sizeof(float) * tiles_n);
				memcpy(tile_flow.ptr(), packed.ptr() + tiles_n, sizeof(float) * tiles_n);
				memcpy(tile_deposit.ptr(), packed.ptr() + 2 * tiles_n, sizeof(float) * tiles_n);
				memcpy(tile_input.ptr(), packed.ptr() + 3 * tiles_n, sizeof(float) * tiles_n);
				last_tile_erosion_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
				return;
			}
		}
	}
	LocalVector<LocalVector<float>> results;
	results.resize(tiles_x * tiles_z);
	tile_input.resize(tile_nx * tile_nz);
	TileJob job{ this, tiles_x, core, apron, &results };
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_erode_tile, &job, tiles_x * tiles_z, -1, true, SNAME("TerrainGenerator3D tiles"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	const int n = tile_nx * tile_nz;
	LocalVector<double> acc;
	LocalVector<double> wsum;
	acc.resize(n * 3);
	wsum.resize(n);
	memset(acc.ptr(), 0, sizeof(double) * n * 3);
	memset(wsum.ptr(), 0, sizeof(double) * n);
	const double fade = MAX(apron * 0.5, 1.0);
	auto ramp = [&](int c, int lo, int hi) -> double {
		// 1 inside [lo, hi], falling to 0 at fade cells outside it.
		const double d = c < lo ? lo - c : (c > hi ? c - hi : 0);
		const double t = CLAMP(1.0 - d / fade, 0.0, 1.0);
		return t * t * (3.0 - 2.0 * t);
	};
	for (int tz = 0; tz < tiles_z; tz++) {
		for (int tx = 0; tx < tiles_x; tx++) {
			const LocalVector<float> &r = results[tz * tiles_x + tx];
			const int x0 = MAX(tx * core - apron, 0);
			const int z0 = MAX(tz * core - apron, 0);
			const int x1 = MIN((tx + 1) * core + apron, tile_nx - 1);
			const int z1 = MIN((tz + 1) * core + apron, tile_nz - 1);
			const int w = x1 - x0 + 1;
			// Edges of the world are no tile border: full weight there.
			const int lo_x = tx == 0 ? 0 : tx * core;
			const int hi_x = tx == tiles_x - 1 ? tile_nx - 1 : (tx + 1) * core;
			const int lo_z = tz == 0 ? 0 : tz * core;
			const int hi_z = tz == tiles_z - 1 ? tile_nz - 1 : (tz + 1) * core;
			for (int z = z0; z <= z1; z++) {
				const double wz = ramp(z, lo_z, hi_z);
				if (wz <= 0.0) {
					continue;
				}
				for (int x = x0; x <= x1; x++) {
					const double wt = wz * ramp(x, lo_x, hi_x);
					if (wt <= 0.0) {
						continue;
					}
					const int li = ((z - z0) * w + (x - x0)) * 4;
					const int gi = z * tile_nx + x;
					acc[gi * 3 + 0] += wt * r[li + 0];
					acc[gi * 3 + 1] += wt * r[li + 1];
					acc[gi * 3 + 2] += wt * r[li + 2];
					wsum[gi] += wt;
					tile_input[gi] = r[li + 3]; // the same in every tile that holds the node
				}
			}
		}
	}
	tile_delta.resize(n);
	tile_flow.resize(n);
	tile_deposit.resize(n);
	for (int i = 0; i < n; i++) {
		const double inv = wsum[i] > 0.0 ? 1.0 / wsum[i] : 0.0;
		tile_delta[i] = float(acc[i * 3 + 0] * inv);
		tile_flow[i] = float(acc[i * 3 + 1] * inv);
		tile_deposit[i] = float(acc[i * 3 + 2] * inv);
	}
	if (!tiles_key.is_empty()) {
		LocalVector<float> packed;
		packed.resize(tiles_n * 4);
		memcpy(packed.ptr(), tile_delta.ptr(), sizeof(float) * tiles_n);
		memcpy(packed.ptr() + tiles_n, tile_flow.ptr(), sizeof(float) * tiles_n);
		memcpy(packed.ptr() + 2 * tiles_n, tile_deposit.ptr(), sizeof(float) * tiles_n);
		memcpy(packed.ptr() + 3 * tiles_n, tile_input.ptr(), sizeof(float) * tiles_n);
		WorldCache::store("erosion_tiles", tiles_key, reinterpret_cast<const uint8_t *>(packed.ptr()), sizeof(float) * packed.size());
	}
	last_tile_erosion_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
}

// A tile's blended core on demand (a block: nodes tx * core to (tx + 1) * core, clipped to the grid): the tiles
// over it added in the whole-world pass's order with its weights, so each node gets the same bytes.
void TerrainGenerator3D::_tile_block_build(int p_bx, int p_bz, LocalVector<float> &r_out) const {
	const int core = tile_core, apron = tile_apron;
	const int bx0 = p_bx * core, bz0 = p_bz * core;
	const int bx1 = MIN((p_bx + 1) * core, tile_nx - 1), bz1 = MIN((p_bz + 1) * core, tile_nz - 1);
	const int bw = bx1 - bx0 + 1, bh = bz1 - bz0 + 1;
	LocalVector<double> acc;
	LocalVector<double> wsum;
	acc.resize_initialized(bw * bh * 3);
	wsum.resize_initialized(bw * bh);
	r_out.resize_initialized(bw * bh * 4);
	const double fade = MAX(apron * 0.5, 1.0);
	auto ramp = [&](int c, int lo, int hi) -> double {
		const double d = c < lo ? lo - c : (c > hi ? c - hi : 0);
		const double t = CLAMP(1.0 - d / fade, 0.0, 1.0);
		return t * t * (3.0 - 2.0 * t);
	};
	const int reach = apron / core + 1; // tiles each side whose apron can reach this core
	for (int tz = MAX(p_bz - reach, 0); tz <= MIN(p_bz + reach, tile_tiles_z - 1); tz++) {
		for (int tx = MAX(p_bx - reach, 0); tx <= MIN(p_bx + reach, tile_tiles_x - 1); tx++) {
			const int x0 = MAX(tx * core - apron, 0);
			const int z0 = MAX(tz * core - apron, 0);
			const int x1 = MIN((tx + 1) * core + apron, tile_nx - 1);
			const int z1 = MIN((tz + 1) * core + apron, tile_nz - 1);
			if (x1 < bx0 || x0 > bx1 || z1 < bz0 || z0 > bz1) {
				continue;
			}
			const int lo_x = tx == 0 ? 0 : tx * core;
			const int hi_x = tx == tile_tiles_x - 1 ? tile_nx - 1 : (tx + 1) * core;
			const int lo_z = tz == 0 ? 0 : tz * core;
			const int hi_z = tz == tile_tiles_z - 1 ? tile_nz - 1 : (tz + 1) * core;
			// Any weight inside this block at all?
			if (ramp(MAX(bx0, MIN(bx1, lo_x)), lo_x, hi_x) <= 0.0 || ramp(MAX(bz0, MIN(bz1, lo_z)), lo_z, hi_z) <= 0.0) {
				continue;
			}
			std::shared_ptr<TileSlot> raw = _tile_slot(tile_raws, uint32_t(tz * tile_tiles_x + tx), TILE_POOL_RAWS);
			{
				MutexLock rl(raw->lock);
				if (!raw->ready) {
					const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
					_erode_tile_raw(tx, tz, raw->v);
					raw->ready = true;
					print_verbose(vformat("TerrainGenerator3D: droplet tile %d, %d eroded on demand in %.0f ms.", tx, tz, double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0));
				}
			}
			const LocalVector<float> &r = raw->v;
			const int w = x1 - x0 + 1;
			for (int z = MAX(z0, bz0); z <= MIN(z1, bz1); z++) {
				const double wz = ramp(z, lo_z, hi_z);
				if (wz <= 0.0) {
					continue;
				}
				for (int x = MAX(x0, bx0); x <= MIN(x1, bx1); x++) {
					const double wt = wz * ramp(x, lo_x, hi_x);
					if (wt <= 0.0) {
						continue;
					}
					const int li = ((z - z0) * w + (x - x0)) * 4;
					const int bi = (z - bz0) * bw + (x - bx0);
					acc[bi * 3 + 0] += wt * r[li + 0];
					acc[bi * 3 + 1] += wt * r[li + 1];
					acc[bi * 3 + 2] += wt * r[li + 2];
					wsum[bi] += wt;
					r_out[bi * 4 + 3] = r[li + 3];
				}
			}
		}
	}
	for (int i = 0; i < bw * bh; i++) {
		const double inv = wsum[i] > 0.0 ? 1.0 / wsum[i] : 0.0;
		r_out[i * 4 + 0] = float(acc[i * 3 + 0] * inv);
		r_out[i * 4 + 1] = float(acc[i * 3 + 1] * inv);
		r_out[i * 4 + 2] = float(acc[i * 3 + 2] * inv);
	}
}

// A pool's slot for a key (made empty when missing), the least recently used dropped past p_max (a reader still
// holding one keeps it alive).
std::shared_ptr<TerrainGenerator3D::TileSlot> TerrainGenerator3D::_tile_slot(HashMap<uint32_t, std::shared_ptr<TileSlot>> &p_pool, uint32_t p_key, int p_max) const {
	MutexLock lock(tile_pool_lock);
	tile_clock++;
	if (std::shared_ptr<TileSlot> *e = p_pool.getptr(p_key)) {
		(*e)->used = tile_clock;
		return *e;
	}
	if (int(p_pool.size()) >= p_max) {
		uint32_t oldest = 0;
		uint64_t best = UINT64_MAX;
		for (const KeyValue<uint32_t, std::shared_ptr<TileSlot>> &kv : p_pool) {
			if (kv.value->used < best) {
				best = kv.value->used;
				oldest = kv.key;
			}
		}
		p_pool.erase(oldest);
	}
	std::shared_ptr<TileSlot> s = std::make_shared<TileSlot>();
	s->used = tile_clock;
	p_pool.insert(p_key, s);
	return s;
}

thread_local int TerrainGenerator3D::far_reads = 0;

bool TerrainGenerator3D::_droplets_skipped() const {
	return tile_lazy && (tile_far_pass || far_reads > 0);
}

real_t TerrainGenerator3D::get_tile_flow(const Vector3 &p_global_position) const {
	return _tile_sample(TILE_FLOW, p_global_position.x, p_global_position.z);
}

// The channel share of the slope-area rule on the droplets' flow (as the shaders' terrain_gully(), which documents it).
real_t TerrainGenerator3D::_gully_channel(real_t p_x, real_t p_z, real_t p_normal_y) const {
	const real_t f = _tile_sample(TILE_FLOW, p_x, p_z);
	const real_t ny = CLAMP(p_normal_y, real_t(0.0), real_t(1.0));
	const real_t s = Math::sqrt(MAX(1.0f - ny * ny, real_t(0.0))) / MAX(ny, real_t(0.05));
	const real_t idx = f * tile_cell * tile_cell * s * s;
	const real_t o = 3.0f * tile_cell;
	const real_t m = 0.25f * (_tile_sample(TILE_FLOW, p_x + o, p_z) + _tile_sample(TILE_FLOW, p_x - o, p_z) + _tile_sample(TILE_FLOW, p_x, p_z + o) + _tile_sample(TILE_FLOW, p_x, p_z - o));
	const real_t conc = f / MAX(m, real_t(0.01));
	return Math::smoothstep(real_t(300.0), real_t(1200.0), idx) * Math::smoothstep(real_t(1.5), real_t(3.0), conc) * (1.0f - Math::smoothstep(real_t(0.97), real_t(0.995), ny));
}

Vector2 TerrainGenerator3D::get_gully_at(const Vector3 &p_global_position, real_t p_normal_y) const {
	if (!_tile_on() || tile_flow_texture.is_null()) {
		return Vector2();
	}
	return Vector2(_gully_channel(p_global_position.x, p_global_position.z, p_normal_y), _tile_sample(TILE_DEPOSIT, p_global_position.x, p_global_position.z));
}

// Gullies cut deeper and narrower than the droplets on the 2 m grid can: an incised channel with steep banks along
// each concentrated flow line (a gully's cross-section is a V or box a few metres wide, its depth growing with the
// stream power, roughly A^0.5 S: Poesen et al. 2003, Kirkby and Bracken 2009). Depth 0.05 sqrt(A) m up to 2 m, half
// that in rock; the channel share (smooth across the line) shapes the banks.
float TerrainGenerator3D::_gully_cut(real_t p_x, real_t p_z) const {
	if (gully_incision <= 0.0 || !_tile_on() || nx < 2) {
		return 0.0f;
	}
	// The slope by central differences, one-sided at the map's edges (a read past the grid is NaN, and a NaN normal
	// passed the channel test below: a high edge, as on an imported map, came back as NaN ground).
	const real_t e = result_cell;
	const real_t xl = MAX(p_x - e, result_rect.position.x), xh = MIN(p_x + e, result_rect.position.x + (nx - 1) * result_cell);
	const real_t zl = MAX(p_z - e, result_rect.position.y), zh = MIN(p_z + e, result_rect.position.y + (ny - 1) * result_cell);
	const real_t hx = (_sample(heights, xh, p_z) - _sample(heights, xl, p_z)) * 2.0f * e / MAX(xh - xl, real_t(1.0e-3));
	const real_t hz = (_sample(heights, p_x, zh) - _sample(heights, p_x, zl)) * 2.0f * e / MAX(zh - zl, real_t(1.0e-3));
	const real_t ny = 2.0f * e / Math::sqrt(hx * hx + hz * hz + 4.0f * e * e);
	if (!(ny > 0.0f)) {
		return 0.0f;
	}
	const real_t ch = _gully_channel(p_x, p_z, ny);
	if (ch <= 0.0) {
		return 0.0f;
	}
	const real_t area = _tile_sample(TILE_FLOW, p_x, p_z) * tile_cell * tile_cell;
	const real_t rk = rock.is_empty() ? 0.0f : CLAMP(_sample(rock, p_x, p_z), 0.0f, 1.0f);
	const real_t d = MIN(0.05f * Math::sqrt(MAX(area, real_t(0.0))), real_t(2.0)) * (1.0f - 0.5f * rk);
	return float(gully_incision * d * ch);
}

real_t TerrainGenerator3D::get_tile_deposit(const Vector3 &p_global_position) const {
	return _tile_sample(TILE_DEPOSIT, p_global_position.x, p_global_position.z);
}

void TerrainGenerator3D::_fill_row(void *p_job, uint32_t p_row) {
	const FillJob *job = static_cast<const FillJob *>(p_job);
	if (job->far) {
		far_reads++;
	}
	float *row = job->out + size_t(p_row) * job->width;
	const real_t z = job->z0 + p_row * job->spacing;
	for (int x = 0; x < job->width; x++) {
		row[x] = job->gen->_ground(job->x0 + x * job->spacing, z);
	}
	if (job->far) {
		far_reads--;
	}
}

// Heights of a regular grid of world points, rows in parallel. Each point is computed on its own, so the result
// does not depend on the thread count.
void TerrainGenerator3D::_fill(real_t p_x0, real_t p_z0, real_t p_spacing, int p_width, int p_rows, float *r_out) const {
	// On-demand droplet tiles: a grid at twice their spacing or coarser cannot carry their cut (it would alias it), and
	// reading it would erode every tile it spans.
	FillJob job{ this, p_x0, p_z0, p_spacing, p_width, r_out, tile_lazy && p_spacing >= 2.0 * tile_cell };
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_fill_row, &job, p_rows, -1, true, SNAME("TerrainGenerator3D"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
}

/* Holes */

bool TerrainGenerator3D::add_hole(const Transform3D &p_box) {
	for (const Hole &h : holes) {
		if (h.box.is_equal_approx(p_box)) {
			return false;
		}
	}
	Hole h;
	h.box = p_box;
	h.inv = p_box.affine_inverse();
	Vector2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
	for (int k = 0; k < 8; k++) {
		const Vector3 c = p_box.xform(Vector3((k & 1) ? 1 : -1, (k & 2) ? 1 : -1, (k & 4) ? 1 : -1));
		lo = lo.min(Vector2(c.x, c.z));
		hi = hi.max(Vector2(c.x, c.z));
	}
	h.rect = Rect2(lo, hi - lo);
	holes.push_back(h);
	_result_changed();
	emit_signal(SNAME("holes_changed"), h.rect);
	return true;
}

void TerrainGenerator3D::clear_holes() {
	if (holes.is_empty()) {
		return;
	}
	Rect2 r = holes[0].rect;
	for (const Hole &h : holes) {
		r = r.merge(h.rect);
	}
	holes.clear();
	_result_changed();
	emit_signal(SNAME("holes_changed"), r);
}

bool TerrainGenerator3D::has_holes_in(const Rect2 &p_rect) const {
	for (const Hole &h : holes) {
		if (h.rect.intersects(p_rect)) {
			return true;
		}
	}
	return false;
}

bool TerrainGenerator3D::is_hole(const Vector3 &p_global_position) const {
	const Vector2 q(p_global_position.x, p_global_position.z);
	real_t y = Math::NaN;
	for (const Hole &h : holes) {
		if (!h.rect.has_point(q)) {
			continue;
		}
		if (Math::is_nan(y)) {
			y = get_height(p_global_position);
			if (Math::is_nan(y)) {
				return false;
			}
		}
		const Vector3 l = h.inv.xform(Vector3(q.x, y, q.y));
		if (Math::abs(l.x) <= 1.0f && Math::abs(l.y) <= 1.0f && Math::abs(l.z) <= 1.0f) {
			return true;
		}
	}
	return false;
}

// A ground column from p_y0 to p_y1 at (x, z) inside a hole: for a heightfield cell whose ground spans those heights
// (a steep wall rises metres across one quad, so its centre's height alone can miss a hole the wall passes through).
bool TerrainGenerator3D::is_hole_span(real_t p_x, real_t p_z, real_t p_y0, real_t p_y1) const {
	const Vector2 q(p_x, p_z);
	for (const Hole &h : holes) {
		if (!h.rect.has_point(q)) {
			continue;
		}
		// The segment from (q, y0) to (q, y1) against the box (slab test in the box's unit frame).
		const Vector3 a = h.inv.xform(Vector3(p_x, p_y0, p_z)), b = h.inv.xform(Vector3(p_x, p_y1, p_z));
		const Vector3 d = b - a;
		real_t t0 = 0.0, t1 = 1.0;
		bool miss = false;
		for (int k = 0; k < 3 && !miss; k++) {
			if (Math::abs(d[k]) < 1e-9f) {
				miss = Math::abs(a[k]) > 1.0f;
				continue;
			}
			real_t ta = (-1.0f - a[k]) / d[k], tb = (1.0f - a[k]) / d[k];
			if (ta > tb) {
				SWAP(ta, tb);
			}
			t0 = MAX(t0, ta);
			t1 = MIN(t1, tb);
			miss = t0 > t1;
		}
		if (!miss) {
			return true;
		}
	}
	return false;
}

TypedArray<Transform3D> TerrainGenerator3D::get_holes() const {
	TypedArray<Transform3D> out;
	for (const Hole &h : holes) {
		out.push_back(h.box);
	}
	return out;
}

real_t TerrainGenerator3D::get_height(const Vector3 &p_global_position) const {
	return _ground(p_global_position.x, p_global_position.z);
}

// get_height() as scripts call it: asked before the ground exists (a script's _ready runs before generate_on_ready's
// deferred run), it says so once per generator, so a NaN does not travel on unnoticed into a camera or a body's
// transform. Engine nodes call get_height() itself and handle the NaN (a weather map reads the ground on entering
// the tree).
real_t TerrainGenerator3D::_get_height_bind(const Vector3 &p_global_position) const {
	if (!has_result()) {
		if (!warned_no_result) {
			warned_no_result = true;
			ERR_PRINT(vformat("TerrainGenerator3D \"%s\": get_height() called before the ground is generated; it returns NaN. Check has_result(), or wait for the \"generated\" signal.", get_name()));
		}
		return NAN;
	}
	warned_no_result = false;
	return get_height(p_global_position);
}

// How far the summer water table lies under the final ground (m; under 0: standing water over it), NaN off the
// dune belt or with dune_slacks off. Slacks are where it is small: the vegetation's slack stand and the damp sand.
real_t TerrainGenerator3D::get_water_table_depth_at(const Vector3 &p_global_position) const {
	if (dune_water_table.size() != uint32_t(nx * ny) || nx < 2 || ny < 2) {
		return NAN;
	}
	const float wt = _sample(dune_water_table, p_global_position.x, p_global_position.z);
	if (Math::is_nan(wt)) {
		return NAN;
	}
	// From the ground as a landscape drawing this generator has it edited at run time (a crater in a slack reaches the
	// table; Landscape3D.edit_heights).
	const real_t edit = Landscape3D::edits_for_source_at(this, p_global_position).x;
	return _ground(p_global_position.x, p_global_position.z) + edit - (wt - DUNE_SUMMER_DROP);
}

// The ground a river on it measures (PhysXRiver3D.base_height_source): the final ground at full resolution, so a
// drawn river's step pools read as the steps they are. Through the physics shape (the grid's cells) a 2 m step was a
// ramp over several metres, which the river ran down as a chute: grey stepped slabs, no falls.
float TerrainGenerator3D::base_height_at(const Vector2 &p_xz) const {
	if (!has_result()) {
		return NAN;
	}
	return float(_ground(p_xz.x, p_xz.y));
}

real_t TerrainGenerator3D::get_base_height(const Vector3 &p_global_position) const {
	return _sample(heights, p_global_position.x, p_global_position.z);
}

real_t TerrainGenerator3D::get_drainage_area(const Vector3 &p_global_position) const {
	return _sample(drainage, p_global_position.x, p_global_position.z);
}

real_t TerrainGenerator3D::get_sediment_depth(const Vector3 &p_global_position) const {
	return _sample(sediment, p_global_position.x, p_global_position.z);
}

Ref<Image> TerrainGenerator3D::_grid_image(const LocalVector<float> &p_grid) const {
	if (nx <= 0 || p_grid.size() != uint32_t(nx * ny)) {
		return Ref<Image>();
	}
	Vector<uint8_t> bytes;
	bytes.resize(nx * ny * sizeof(float));
	memcpy(bytes.ptrw(), p_grid.ptr(), bytes.size());
	return Image::create_from_data(nx, ny, false, Image::FORMAT_RF, bytes);
}

Ref<Image> TerrainGenerator3D::get_height_image() const {
	return _grid_image(heights);
}

// The final ground (simulated plus detail) on a regular grid of world points, rows in parallel: p_size points from
// p_origin (x, z) every p_spacing metres. NaN outside the generated rectangle.
Ref<Image> TerrainGenerator3D::sample_heights(const Vector2 &p_origin, real_t p_spacing, const Vector2i &p_size) const {
	ERR_FAIL_COND_V(p_size.x <= 0 || p_size.y <= 0 || p_size.x > 16384 || p_size.y > 16384, Ref<Image>());
	ERR_FAIL_COND_V(p_spacing <= 0.0, Ref<Image>());
	Vector<uint8_t> bytes;
	bytes.resize(size_t(p_size.x) * p_size.y * sizeof(float));
	_fill(p_origin.x, p_origin.y, p_spacing, p_size.x, p_size.y, reinterpret_cast<float *>(bytes.ptrw()));
	return Image::create_from_data(p_size.x, p_size.y, false, Image::FORMAT_RF, bytes);
}

Ref<Image> TerrainGenerator3D::get_drainage_image() const {
	return _grid_image(drainage);
}

Ref<Image> TerrainGenerator3D::get_sediment_image() const {
	return _grid_image(sediment);
}

Ref<Image> TerrainGenerator3D::get_uplift_image() const {
	return _grid_image(uplift_field);
}

/* Geology and rivers */

real_t TerrainGenerator3D::get_soil_depth(const Vector3 &p_global_position) const {
	return MAX(_sample(soil, p_global_position.x, p_global_position.z), 0.0f);
}

real_t TerrainGenerator3D::get_rock_exposure(const Vector3 &p_global_position) const {
	return CLAMP(_sample(rock, p_global_position.x, p_global_position.z), 0.0f, 1.0f);
}

real_t TerrainGenerator3D::get_talus(const Vector3 &p_global_position) const {
	return CLAMP(_sample(talus, p_global_position.x, p_global_position.z), 0.0f, 1.0f);
}

real_t TerrainGenerator3D::get_scree_sorting(const Vector3 &p_global_position) const {
	if (scree_sorting.size() != uint32_t(nx * ny) || nx <= 0) {
		return 0.0;
	}
	return CLAMP(_sample(scree_sorting, p_global_position.x, p_global_position.z), 0.0f, 1.0f);
}

real_t TerrainGenerator3D::get_rock_hardness(const Vector3 &p_global_position) const {
	if (hardness.size() != uint32_t(nx * ny) || nx <= 0) {
		return 0.0;
	}
	return CLAMP(_sample(hardness, p_global_position.x, p_global_position.z), 0.0f, 1.0f);
}

// Places along the rivers for lakes and falls: every river point carrying at least p_min_discharge (m3/s, in
// river_month), with how far the river drops over the next p_run metres downstream. Each is a Dictionary: position
// (on the ground), discharge, area (drainage, m2), drop (m over p_run), run (m actually measured, shorter at a mouth),
// river and index (as in get_rivers(p_min_area)). Ordered by river, then downstream.
Array TerrainGenerator3D::get_river_sites(real_t p_min_area, real_t p_min_discharge, real_t p_run) const {
	Array out;
	if (heights.size() != uint32_t(nx * ny)) {
		return out;
	}
	const Array rivers = _rivers(p_min_area, true);
	const real_t run = MAX(p_run, real_t(0.0));
	for (int r = 0; r < rivers.size(); r++) {
		const Dictionary d = rivers[r];
		const PackedInt32Array cells = d["cells"];
		const PackedVector3Array pts = d["points"];
		const PackedFloat32Array areas = d["areas"];
		// Distance along the river from its first point, to find the point p_run further down.
		LocalVector<real_t> along;
		along.resize(pts.size());
		real_t acc = 0.0;
		for (int k = 0; k < pts.size(); k++) {
			acc += k > 0 ? Vector2(pts[k].x - pts[k - 1].x, pts[k].z - pts[k - 1].z).length() : 0.0;
			along[k] = acc;
		}
		int e = 0;
		for (int k = 0; k < cells.size() && k < pts.size(); k++) {
			const float q = _flow(cells[k], river_month);
			if (q < p_min_discharge) {
				continue;
			}
			e = MAX(e, k);
			while (e + 1 < pts.size() && along[e] - along[k] < run) {
				e++;
			}
			const Vector3 top(pts[k].x, _ground(pts[k].x, pts[k].z), pts[k].z);
			const real_t below = _ground(pts[e].x, pts[e].z);
			Dictionary w;
			w["position"] = top;
			w["discharge"] = q;
			w["area"] = k < areas.size() ? real_t(areas[k]) : real_t(0.0);
			w["drop"] = top.y - below;
			w["run"] = along[e] - along[k];
			w["river"] = r;
			w["index"] = k;
			out.push_back(w);
		}
	}
	return out;
}

// Waterfalls along the rivers: runs of the channel steeper than 45 degrees in the eroded heights (soft rock stands at
// critical_slope at most, so only hard rock makes them) that drop at least p_min_height. Each is a Dictionary: top
// and bottom (the lip and the foot, on the ground), height, width and discharge (of the river at the lip), river
// (index in get_rivers(p_min_area)), index (of the lip in that river's points) and hardness (of the rock at the lip).
Array TerrainGenerator3D::get_waterfalls(real_t p_min_area, real_t p_min_height) const {
	Array out;
	if (heights.size() != uint32_t(nx * ny)) {
		return out;
	}
	// On-demand droplet tiles: the falls read the ground as the spray map's do (before the droplets), so listing
	// them never erodes the whole world.
	FarRead far(tile_lazy);
	const Array rivers = _rivers(p_min_area, true);
	// The lips by the result cell their origin is in: a fall matches a lip within half a cell, so only the 3 x 3
	// cells round it are looked at, not every lip (tens of thousands on a large world).
	HashMap<Vector2i, LocalVector<int>> lip_cells;
	auto lip_cell = [&](const Vector2 &p_at) {
		return Vector2i(int(Math::floor((p_at.x - result_rect.position.x) / result_cell)), int(Math::floor((p_at.y - result_rect.position.y) / result_cell)));
	};
	for (uint32_t i = 0; i < lips.size(); i++) {
		lip_cells[lip_cell(lips[i].origin)].push_back(int(i));
	}
	// The first lip (in lip order) within half a cell of p_at that p_ok accepts, or -1.
	auto lip_near = [&](const Vector2 &p_at, auto &&p_ok) {
		const Vector2i c = lip_cell(p_at);
		int best = -1;
		for (int dz = -1; dz <= 1; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				const LocalVector<int> *list = lip_cells.getptr(c + Vector2i(dx, dz));
				if (!list) {
					continue;
				}
				for (int i : *list) {
					if ((best < 0 || i < best) && lips[i].origin.distance_to(p_at) < 0.5f * result_cell && p_ok(lips[i])) {
						best = i;
					}
				}
			}
		}
		return best;
	};
	// The rivers in parallel (each fall reads the ground along its face, thousands of samples on a long one), each
	// river's falls in its own list, joined in river order.
	LocalVector<Array> per_river;
	per_river.resize(rivers.size());
	TerrainClimate::parallel_for(rivers.size(), [&](int r) {
		FarRead far_r(tile_lazy);
		Array &ro = per_river[r];
		const Dictionary d = rivers[r];
		const PackedInt32Array cells = d["cells"];
		const PackedVector3Array pts = d["points"];
		const PackedFloat32Array widths = d["widths"];
		const PackedFloat32Array areas = d["areas"];
		auto steep = [&](int a) {
			const int u = cells[a], v = cells[a + 1];
			const real_t run = result_cell * Math::sqrt(real_t((u % nx - v % nx) * (u % nx - v % nx) + (u / nx - v / nx) * (u / nx - v / nx)));
			return heights[u] - heights[v] > run;
		};
		int k = 0;
		while (k + 1 < cells.size()) {
			if (!steep(k)) {
				k++;
				continue;
			}
			int e = k;
			while (e + 1 < cells.size() && steep(e)) {
				e++;
			}
			Vector3 top = Vector3(_cell_position(cells[k]).x, _ground(_cell_position(cells[k]).x, _cell_position(cells[k]).z), _cell_position(cells[k]).z);
			Vector3 bottom = Vector3(_cell_position(cells[e]).x, _ground(_cell_position(cells[e]).x, _cell_position(cells[e]).z), _cell_position(cells[e]).z);
			// A lip worn back up a gorge: the fall is at the gorge's head, from its brink to the slot floor below.
			const int worn = lip_near(Vector2(top.x, top.z), [](const FallLip &p_l) { return p_l.top.distance_to(p_l.origin) > 0.5f; });
			if (worn >= 0) {
				const FallLip &l = lips[worn];
				const Vector2 brink = l.top + l.dir * (0.5f * l.run - 0.5f * LIP_FACE - 0.5f);
				const Vector2 foot = l.top + l.dir * (0.5f * l.run + 0.5f * LIP_FACE + 1.0f);
				top = Vector3(brink.x, _ground(brink.x, brink.y), brink.y);
				bottom = Vector3(foot.x, _ground(foot.x, foot.y), foot.y);
			}
			const real_t drop = heights[cells[k]] - heights[cells[e]];
			if (drop >= p_min_height) {
				Dictionary w;
				w["top"] = top;
				w["bottom"] = bottom;
				w["height"] = top.y - bottom.y;
				w["width"] = widths[k];
				w["discharge"] = _flow(cells[k], river_month);
				w["river"] = r;
				w["index"] = k;
				w["hardness"] = get_rock_hardness(top);
				// Free fall: the jet leaving the brink at critical depth (v = (g q)^(1/3), q per metre of width) clears
				// the face over the drop when it travels further out than the face recedes.
				const real_t q = real_t(w["discharge"]) / MAX(widths[k], 0.5f);
				const real_t v = TerrainDMath::pow(9.81f * MAX(q, real_t(0.0)), real_t(1.0 / 3.0));
				const real_t hgt = MAX(top.y - bottom.y, real_t(0.0));
				const real_t throw_m = v * Math::sqrt(2.0f * hgt / 9.81f);
				const Vector3 cell_top = _cell_position(cells[k]);
				const bool lipped = lip_near(Vector2(cell_top.x, cell_top.z), [](const FallLip &) { return true; }) >= 0;
				const real_t face = lipped ? LIP_FACE : Vector2(top.x - bottom.x, top.z - bottom.z).length();
				w["face_run"] = face;
				w["jet_throw"] = throw_m;
				w["free_fall"] = throw_m > face;
				_fall_contract(w, pts, k, e, cells, widths[k], v);
				// A step drowned by a lake or the sea is no fall: its brink is under standing water.
				const Vector3 brink = w["top"];
				const real_t wl = get_water_level(brink);
				// Also no fall once the brink sits in the channel: a cell on a slot's edge measured the wall, not the bed.
				if ((Math::is_nan(wl) || wl <= brink.y + 0.5f) && real_t(w["height"]) >= p_min_height) {
					ro.push_back(w);
				}
			}
			k = e;
		}
	});
	for (const Array &ro : per_river) {
		out.append_array(ro);
	}
	if (spring_lines) {
		_spring_falls(out, p_min_height);
	}
	return out;
}

// Contact springs (docs/ideas/steep-ranges.md, "Falls that start on the face: spring lines"). Each hard band is a
// perched aquifer on the soft rock under it: water that soaks in where the band crops out runs down the band's base
// (Dupuit-Forchheimer: on a thin aquifer over a dipping aquitard the base's slope drives the flow; routed D8 down it,
// as the structural first-order model; Toth 1963, Freeze and Cherry 1979) and leaves where the base crops out on the
// ground: a spring line, the water gathered at the base's lows (Ford and Williams 2007, ch. 7). Each spring drains its
// share of the band as a linear reservoir, Q = S / k (Maillet 1905), month by month to the periodic state.
void TerrainGenerator3D::_build_springs() const {
	spring_cache.clear();
	// The mouths read the ground without the on-demand droplet tiles' cut, whoever asks first (as inside generate(),
	// where they are found): the same springs for every reader, and no tile eroded world-wide to place them.
	const FarRead far;
	const int n = nx * ny;
	if (!spring_lines || !strata_enabled || n <= 0 || heights.size() != uint32_t(n) || strata_shift.size() != uint32_t(n)) {
		return;
	}
	const double S = MAX(double(strata_spacing), 1.0);
	const double f = CLAMP(double(strata_hard_fraction), 0.0, 1.0);
	const double area = double(result_cell) * double(result_cell);
	const double infil = CLAMP(double(spring_infiltration), 0.0, 1.0);
	if (infil <= 0.0 || f <= 0.0) {
		return;
	}
	// Each cell's band at the surface, and the bands that crop out anywhere.
	LocalVector<int> top_band;
	top_band.resize(n);
	int lmin = INT_MAX, lmax = INT_MIN;
	for (int i = 0; i < n; i++) {
		const double q = double(heights[i]) + double(strata_shift[i]);
		top_band[i] = Math::is_finite(q) ? int(Math::floor(q / S)) : INT_MIN;
		if (top_band[i] != INT_MIN) {
			lmin = MIN(lmin, top_band[i]);
			lmax = MAX(lmax, top_band[i]);
		}
	}
	if (lmin > lmax) {
		return;
	}
	// The month's water yield per cell (mm): the climate's runoff, or river_runoff spread over the year.
	LocalVector<float> yield;
	yield.resize(n * 12);
	for (int i = 0; i < n; i++) {
		const Vector3 c = _cell_position(i);
		for (int m = 0; m < 12; m++) {
			yield[i * 12 + m] = runoff_n > 0 ? MAX(_runoff_sample(m, c.x, c.z), 0.0f) : float(double(river_runoff) * TerrainRunoff::DAYS[m] / 365.0);
		}
	}
	static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
	static const int DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
	LocalVector<double> yc;
	LocalVector<double> acc;
	LocalVector<double> rarea;
	LocalVector<int> order;
	yc.resize(n);
	acc.resize(n * 12);
	rarea.resize(n);
	HashMap<int64_t, int> exit_slot; // (band, cell) -> spring
	for (int L = lmin; L <= lmax; L++) {
		const double base = double(L) * S;
		order.clear();
		bool any_recharge = false;
		for (int i = 0; i < n; i++) {
			yc[i] = base - double(strata_shift[i]);
			rarea[i] = 0.0;
			for (int m = 0; m < 12; m++) {
				acc[i * 12 + m] = 0.0;
			}
			if (top_band[i] < L) {
				continue; // the band's base is above the ground here: eroded away
			}
			order.push_back(i);
			// Recharge where the band's hard rock is the ground (the soft rock over it is the aquitard of the next).
			if (top_band[i] == L) {
				const double phase = (double(heights[i]) + double(strata_shift[i]) - base) / S;
				if (phase < f) {
					rarea[i] = area;
					for (int m = 0; m < 12; m++) {
						acc[i * 12 + m] = infil * double(yield[i * 12 + m]) * 1.0e-3 * area / (TerrainRunoff::DAYS[m] * 86400.0);
					}
					any_recharge = true;
				}
			}
		}
		if (!any_recharge) {
			continue;
		}
		// Down the base from its highest point: each cell hands its water to the steepest descent of the base.
		std::sort(order.ptr(), order.ptr() + order.size(), [&](int a, int b) { return yc[a] > yc[b] || (yc[a] == yc[b] && a < b); });
		for (const int i : order) {
			bool wet = false;
			for (int m = 0; m < 12; m++) {
				wet = wet || acc[i * 12 + m] > 0.0;
			}
			if (!wet) {
				continue;
			}
			const int x = i % nx, z = i / nx;
			int best = -1;
			double best_s = 0.0;
			for (int d = 0; d < 8; d++) {
				const int xx = x + DX[d], zz = z + DZ[d];
				if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
					continue;
				}
				const int j = zz * nx + xx;
				const double run = (d < 4 ? 1.0 : Math::SQRT2) * double(result_cell);
				const double sl = (yc[i] - (top_band[j] >= L ? yc[j] : base - double(strata_shift[j]))) / run;
				if (sl > best_s) {
					best_s = sl;
					best = j;
				}
			}
			if (best < 0) {
				continue; // a low in the base, or the map's edge: the water leaks to depth
			}
			if (top_band[best] >= L) {
				for (int m = 0; m < 12; m++) {
					acc[best * 12 + m] += acc[i * 12 + m];
				}
				rarea[best] += rarea[i];
				continue;
			}
			// The base crops out between i and best: a spring on the ground where it meets the base.
			const int64_t key = (int64_t(L) << 32) | int64_t(uint32_t(i));
			int slot;
			if (const int *sp = exit_slot.getptr(key)) {
				slot = *sp;
			} else {
				slot = int(spring_cache.size());
				exit_slot.insert(key, slot);
				ContactSpring c;
				c.band = L;
				c.cell = i;
				const Vector3 a = _cell_position(i), b = _cell_position(best);
				const double ga = double(heights[i]) - yc[i];
				const double gb = double(heights[best]) - (base - double(strata_shift[best]));
				const double t = CLAMP(ga / MAX(ga - gb, 1e-6), 0.0, 1.0);
				const real_t px = Math::lerp(a.x, b.x, real_t(t)), pz = Math::lerp(a.z, b.z, real_t(t));
				c.position = Vector3(px, _ground(px, pz), pz);
				c.direction = Vector2(b.x - a.x, b.z - a.z).normalized();
				spring_cache.push_back(c);
			}
			ContactSpring &c = spring_cache[slot];
			for (int m = 0; m < 12; m++) {
				c.months[m] += float(acc[i * 12 + m]); // recharge for now; the reservoir below turns it into flow
			}
			c.recharge_area += float(rarea[i]);
		}
	}
	// Springs a cell or two apart along one outcrop are one spring line's neighbours: the water gathers at the larger
	// (the base's lowest point), so the smaller give their water to it.
	LocalVector<int> ids;
	for (uint32_t k = 0; k < spring_cache.size(); k++) {
		double y = 0.0;
		for (int m = 0; m < 12; m++) {
			y += spring_cache[k].months[m];
		}
		spring_cache[k].mean = float(y / 12.0);
		ids.push_back(int(k));
	}
	std::sort(ids.ptr(), ids.ptr() + ids.size(), [&](int a, int b) { return spring_cache[a].mean > spring_cache[b].mean || (spring_cache[a].mean == spring_cache[b].mean && a < b); });
	LocalVector<uint8_t> gone;
	gone.resize(spring_cache.size());
	memset(gone.ptr(), 0, gone.size());
	const real_t merge = 2.5f * result_cell;
	for (uint32_t a = 0; a < ids.size(); a++) {
		if (gone[ids[a]]) {
			continue;
		}
		ContactSpring &big = spring_cache[ids[a]];
		for (uint32_t b = a + 1; b < ids.size(); b++) {
			ContactSpring &small = spring_cache[ids[b]];
			if (gone[ids[b]] || small.band != big.band || Vector2(small.position.x - big.position.x, small.position.z - big.position.z).length() > merge) {
				continue;
			}
			for (int m = 0; m < 12; m++) {
				big.months[m] += small.months[m];
			}
			big.recharge_area += small.recharge_area;
			gone[ids[b]] = 1;
		}
	}
	// The aquifer as a linear reservoir per spring: storage S drains at S / k. Within a month of constant recharge R,
	// S(t) = R k + (S0 - R k) e^(-t / k); the month's mean flow is R less the storage gained over the month. Six years
	// from empty reach the periodic state for k up to a year.
	const double k = MAX(double(spring_recession), 1.0) * 86400.0;
	LocalVector<ContactSpring> kept;
	for (uint32_t s = 0; s < spring_cache.size(); s++) {
		if (gone[s]) {
			continue;
		}
		ContactSpring c = spring_cache[s];
		double store = 0.0;
		double q[12] = {};
		for (int year = 0; year < 6; year++) {
			for (int m = 0; m < 12; m++) {
				const double dt = TerrainRunoff::DAYS[m] * 86400.0;
				const double r = c.months[m];
				const double end = r * k + (store - r * k) * Math::exp(-dt / k);
				q[m] = MAX(r - (end - store) / dt, 0.0);
				store = end;
			}
		}
		double y = 0.0;
		for (int m = 0; m < 12; m++) {
			c.months[m] = float(q[m]);
			y += q[m] * TerrainRunoff::DAYS[m];
		}
		c.mean = float(y / 365.0);
		if (c.mean >= float(spring_min_discharge)) {
			// The way the water leaves: down the ground's fall line at the mouth (the routing's last step only says
			// which side of the outcrop the cell lay).
			const real_t e = MAX(real_t(2.0), real_t(0.25) * result_cell);
			const Vector2 down(_ground(c.position.x - e, c.position.z) - _ground(c.position.x + e, c.position.z), _ground(c.position.x, c.position.z - e) - _ground(c.position.x, c.position.z + e));
			if (down.length() > 1e-4f) {
				c.direction = down.normalized();
			}
			kept.push_back(c);
		}
	}
	spring_cache = kept;
}

Array TerrainGenerator3D::get_contact_springs(real_t p_min_discharge) const {
	MutexLock lock(spring_mutex);
	if (!spring_cache_valid) {
		_build_springs();
		spring_cache_valid = true;
	}
	Array out;
	for (uint32_t s = 0; s < spring_cache.size(); s++) {
		const ContactSpring &c = spring_cache[s];
		if (c.mean < p_min_discharge) {
			continue;
		}
		Dictionary d;
		d["position"] = c.position;
		d["direction"] = Vector3(c.direction.x, 0, c.direction.y);
		d["band"] = c.band;
		PackedFloat32Array months;
		for (int m = 0; m < 12; m++) {
			months.push_back(c.months[m]);
		}
		d["discharge_months"] = months;
		d["mean"] = c.mean;
		d["discharge"] = river_month >= 0 && river_month < 12 ? c.months[river_month] : c.mean;
		d["recharge_area"] = c.recharge_area;
		d["id"] = vformat("s%d_%d_%d", c.band, int(Math::round(c.position.x)), int(Math::round(c.position.z)));
		out.push_back(d);
	}
	return out;
}

// Springs whose water leaves down a face: from the mouth down the ground's fall line in 1 m steps to the foot (the
// first 3 m no steeper than 19 degrees, as a river fall's ledge test), or to standing water. A fall when the drop is at
// least p_min_height and the way down averages 35 degrees or steeper; the same record as a river's fall
// (_fall_contract), with source "spring", its id and its flow by month.
void TerrainGenerator3D::_spring_falls(Array &r_out, real_t p_min_height) const {
	Array springs = get_contact_springs(spring_min_discharge);
	for (int s = 0; s < springs.size(); s++) {
		Dictionary sp = springs[s];
		sp["source"] = "spring";
	}
	// Karst springs (WorldCaves resurgences) whose mouth stands on a face: a cave spring high on a wall pours down it
	// (Slap Boka, Slovenia, 106 m out of a cave mouth on a cliff). One record per resurgence.
	if (WorldContracts::caves()->has_provider()) {
		HashSet<int> seen;
		const Array rivers = get_rivers(1.0e5, true);
		for (int r = 0; r < rivers.size(); r++) {
			const Dictionary d = rivers[r];
			const int id = d.get("resurgence", -1);
			if (id < 0 || !d.has("spring_flow_months") || seen.has(id)) {
				continue;
			}
			seen.insert(id);
			Dictionary sp;
			sp["position"] = d["spring_position"];
			sp["direction"] = d["spring_direction"];
			sp["discharge_months"] = d["spring_flow_months"];
			sp["discharge"] = d["spring_flow"];
			sp["mean"] = d["spring_mean"];
			sp["band"] = -1;
			sp["id"] = vformat("k%d", id);
			sp["source"] = "karst";
			sp["resurgence"] = id;
			springs.push_back(sp);
		}
	}
	// The springs in parallel (each walks its face down, thousands of ground samples), kept in their order.
	LocalVector<Dictionary> found;
	found.resize(springs.size());
	TerrainClimate::parallel_for(springs.size(), [&](int s) {
		// The ground without the on-demand droplet tiles' cut, as the springs are found: a path does not erode every
		// tile it crosses, and every reader gets the same falls (also inside generate(), before the tiles).
		const FarRead far;
		const Dictionary sp = springs[s];
		const Vector3 top = sp["position"];
		const Vector3 dir3 = sp["direction"];
		Vector2 dir(dir3.x, dir3.z);
		// The foot: where the way down has averaged under 19 degrees for WIN metres (a face's ledges, treads a few
		// metres deep between risers, do not end it), or standing water.
		constexpr int WIN = 20;
		LocalVector<Vector3> path;
		path.push_back(top);
		Vector3 p = top;
		const real_t e = 1.0;
		int foot = -1;
		for (int i = 1; i <= 4000; i++) {
			const Vector2 down(_ground(p.x - e, p.z) - _ground(p.x + e, p.z), _ground(p.x, p.z - e) - _ground(p.x, p.z + e));
			if (down.length() > 1e-4f) {
				dir = (down.normalized() * 0.8f + dir * 0.2f).normalized();
			}
			const Vector3 q(p.x + dir.x, 0, p.z + dir.y);
			const real_t g = _ground(q.x, q.z);
			if (!Math::is_finite(g)) {
				break;
			}
			p = Vector3(q.x, g, q.z);
			path.push_back(p);
			const real_t wl = get_water_level(p);
			if (Math::is_finite(wl) && wl > g + 0.1f) {
				foot = i;
				break;
			}
			if (i >= WIN && path[i - WIN].y - g < 0.35f * WIN) {
				// The foot is where that gentle stretch began: the last step down it steeper than 19 degrees.
				foot = i - WIN;
				for (int j = i - WIN + 1; j <= i; j++) {
					if (path[j - 1].y - path[j].y > 0.35f) {
						foot = j;
					}
				}
				break;
			}
		}
		if (foot <= 0) {
			print_verbose(vformat("TerrainGenerator3D: spring %s: no foot found (%d steps).", String(sp["id"]), int(path.size())));
			return;
		}
		const Vector3 bottom = path[foot];
		const real_t run = real_t(foot);
		print_verbose(vformat("TerrainGenerator3D: spring %s: %.1f m down over %.0f m to %s.", String(sp["id"]), top.y - bottom.y, run, bottom));
		const real_t height = top.y - bottom.y;
		if (height < p_min_height || run <= 0.0 || height / run < 0.7f) {
			return;
		}
		const real_t discharge = sp["discharge"];
		const real_t width = MAX(real_t(river_width_coefficient) * Math::sqrt(MAX(real_t(sp["mean"]), real_t(0.0))), real_t(0.5));
		Dictionary w;
		w["top"] = top;
		w["bottom"] = bottom;
		w["height"] = height;
		w["width"] = width;
		w["discharge"] = discharge;
		w["river"] = -1;
		w["index"] = 0;
		w["hardness"] = get_rock_hardness(top + Vector3(0, 1, 0));
		const real_t q = discharge / width;
		const real_t v = TerrainDMath::pow(9.81f * MAX(q, real_t(0.0)), real_t(1.0 / 3.0));
		const real_t throw_m = v * Math::sqrt(2.0f * height / 9.81f);
		const real_t face = Vector2(top.x - bottom.x, top.z - bottom.z).length();
		w["face_run"] = face;
		w["jet_throw"] = throw_m;
		w["free_fall"] = throw_m > face;
		PackedVector3Array pts;
		pts.push_back(top);
		pts.push_back(bottom);
		PackedInt32Array cells;
		const int x0 = CLAMP(int(Math::round((top.x - result_rect.position.x) / result_cell)), 0, nx - 1);
		const int z0 = CLAMP(int(Math::round((top.z - result_rect.position.y) / result_cell)), 0, ny - 1);
		const int x1 = CLAMP(int(Math::round((bottom.x - result_rect.position.x) / result_cell)), 0, nx - 1);
		const int z1 = CLAMP(int(Math::round((bottom.z - result_rect.position.y) / result_cell)), 0, ny - 1);
		cells.push_back(z0 * nx + x0);
		cells.push_back(z1 * nx + x1);
		_fall_contract(w, pts, 0, 1, cells, width, v);
		w["id"] = sp["id"];
		w["discharge_months"] = sp["discharge_months"];
		w["source"] = sp["source"];
		w["spring"] = s;
		w["band"] = sp["band"];
		if (sp.has("resurgence")) {
			w["resurgence"] = sp["resurgence"];
		}
		found[s] = w;
	});
	for (const Dictionary &w : found) {
		if (!w.is_empty()) {
			r_out.push_back(w);
		}
	}
}

// The rest of a fall's record for the water code (docs/ideas/terrain-generation.md, "Fall data for the water"):
// the lip across its width with each part's share of the flow, the face down three lines, its tiers and ledges, the
// form, power, impact speed, the flow by month and a stable id.
void TerrainGenerator3D::_fall_contract(Dictionary &r_fall, const PackedVector3Array &p_pts, int p_k, int p_e, const PackedInt32Array &p_cells, real_t p_width, real_t p_v0) const {
	Vector3 top = r_fall["top"];
	const Vector3 bottom = r_fall["bottom"];
	real_t height = MAX(real_t(r_fall["height"]), real_t(0.0));
	const real_t discharge = r_fall["discharge"];
	Vector2 dir = Vector2(bottom.x - top.x, bottom.z - top.z);
	real_t span = dir.length();
	dir = span > 1e-4 ? dir / span : Vector2(0, 1);
	// The river's cell can sit on the edge of a slot narrower than the grid (a gorge, a cascade in a cleft): the brink
	// is the channel, the lowest ground across the flow within a channel width each side, so `top` moves there.
	const real_t lw0 = MAX(p_width, real_t(2.0));
	{
		const Vector2 ac(-dir.y, dir.x);
		Vector2 best(top.x, top.z);
		real_t best_g = _ground(top.x, top.z);
		for (int i = -16; i <= 16; i++) {
			const Vector2 q = Vector2(top.x, top.z) + ac * (real_t(i) / 16.0f * lw0);
			const real_t g = _ground(q.x, q.y);
			if (g < best_g - 0.01f) {
				best_g = g;
				best = q;
			}
		}
		if (best != Vector2(top.x, top.z)) {
			top = Vector3(best.x, best_g, best.y);
			height = MAX(top.y - bottom.y, real_t(0.0));
			r_fall["top"] = top;
			r_fall["height"] = height;
			dir = Vector2(bottom.x - top.x, bottom.z - top.z);
			span = dir.length();
			dir = span > 1e-4 ? dir / span : Vector2(0, 1);
		}
	}
	const Vector2 across(-dir.y, dir.x);
	r_fall["direction"] = Vector3(dir.x, 0, dir.y);
	// Stable id: the river and the distance down it to the lip (the same for the same seed and settings).
	real_t along = 0.0;
	for (int i = 1; i <= p_k && i < p_pts.size(); i++) {
		along += Vector2(p_pts[i].x - p_pts[i - 1].x, p_pts[i].z - p_pts[i - 1].z).length();
	}
	r_fall["id"] = vformat("r%d_%dm", int(r_fall["river"]), int(Math::round(along)));
	// The lip: 8 points across the channel at the brink, the ground under each, and each one's share of the flow by
	// Manning's law across the section (unit discharge goes as depth^(5/3) under a common water surface; the surface
	// is set by the river's width at the lip, so the deepest part of the brink carries most).
	real_t lw = lw0;
	// Water surface: the brink's lowest point plus the critical depth of the whole flow over the width.
	const real_t yc = TerrainDMath::pow(MAX(discharge, real_t(0.0)) / lw, real_t(2.0 / 3.0)) / TerrainDMath::pow(real_t(9.81), real_t(1.0 / 3.0));
	const real_t surface = top.y + MAX(yc, real_t(0.02));
	// The lip spans the wetted width only: from the channel out each way until the ground rises above the water
	// (at most half the river's width), so no lip point climbs the slot's walls.
	real_t ext[2] = { 0.0, 0.0 };
	for (int sgn = 0; sgn < 2; sgn++) {
		const real_t sd = sgn == 0 ? -1.0f : 1.0f;
		const real_t step = 0.5f * lw0 / 16.0f;
		for (int i = 1; i <= 16; i++) {
			const Vector2 q = Vector2(top.x, top.z) + across * (sd * step * i);
			if (_ground(q.x, q.y) > surface) {
				break;
			}
			ext[sgn] = step * i;
		}
	}
	const real_t wet_w = ext[0] + ext[1];
	const real_t centre = 0.5f * (ext[1] - ext[0]);
	// At least half the river's width: the grid's V-shaped bed is narrower than the channel it stands for.
	lw = MAX(wet_w, real_t(0.5) * lw0);
	PackedVector3Array lip;
	PackedFloat32Array share;
	for (int i = 0; i < 8; i++) {
		const real_t o = centre + (real_t(i) / 7.0 - 0.5) * lw;
		const Vector2 q = Vector2(top.x, top.z) + across * o;
		const real_t g = _ground(q.x, q.y);
		lip.push_back(Vector3(q.x, g, q.y));
	}
	real_t total = 0.0;
	for (int i = 0; i < 8; i++) {
		const real_t dpt = MAX(surface - lip[i].y, real_t(0.0));
		const real_t sh = TerrainDMath::pow(dpt, real_t(5.0 / 3.0));
		share.push_back(sh);
		total += sh;
	}
	for (int i = 0; i < 8; i++) {
		share.set(i, total > 0.0 ? share[i] / total : real_t(1.0 / 8.0));
	}
	r_fall["lip_points"] = lip;
	r_fall["lip_share"] = share;
	r_fall["lip_width"] = lw;
	r_fall["overhang"] = 0.0; // a heightfield cannot undercut; the free-fall test above stands in for it
	// The hard bed the lip stands on: a strata band's thickness, or none on ordinary rock.
	r_fall["caprock"] = (strata_enabled && get_rock_hardness(top) >= 0.5f) ? real_t(strata_spacing * strata_hard_fraction) : real_t(0.0);
	// Face profiles down three lines (left, centre, right of the lip): 16 samples of (run from the lip, height
	// below it, overhang flag 0) from the brink to a little past the foot.
	const real_t reach = span + 8.0f;
	Array faces;
	for (int line = 0; line < 3; line++) {
		const real_t o = (real_t(line) - 1.0f) * 0.35f * lw;
		PackedVector3Array prof;
		for (int i = 0; i < 16; i++) {
			const real_t run = reach * real_t(i) / 15.0f;
			const Vector2 q = Vector2(top.x, top.z) + across * o + dir * run;
			prof.push_back(Vector3(run, _ground(q.x, q.y) - top.y, 0.0));
		}
		faces.push_back(prof);
	}
	r_fall["face_profiles"] = faces;
	// Tiers and ledges down the centre line at 1 m: a ledge is a stretch at most 0.35 steep (19 degrees) at least
	// 2 m long between steeper drops of 2 m or more; the drops between ledges are the tiers.
	Array tiers, ledges;
	{
		const int steps = MAX(2, int(Math::ceil(reach)));
		real_t prev = top.y;
		real_t tier_top = top.y;
		Vector3 tier_top_p = top;
		real_t flat = 0.0;
		Vector3 flat_start;
		for (int i = 1; i <= steps; i++) {
			const real_t run = reach * real_t(i) / steps;
			const Vector2 q = Vector2(top.x, top.z) + dir * run;
			const real_t g = _ground(q.x, q.y);
			const real_t dz = prev - g;
			const real_t dx = reach / steps;
			if (dz <= 0.35f * dx) {
				if (flat == 0.0) {
					flat_start = Vector3(q.x, g, q.y);
				}
				flat += dx;
			} else {
				if (flat >= 2.0f && tier_top - flat_start.y >= 2.0f && run < span) {
					Dictionary t;
					t["top"] = tier_top_p;
					t["bottom"] = flat_start;
					t["height"] = tier_top - flat_start.y;
					tiers.push_back(t);
					Dictionary l;
					l["position"] = flat_start;
					l["depth"] = flat;
					ledges.push_back(l);
					tier_top = flat_start.y;
					tier_top_p = flat_start;
				}
				flat = 0.0;
			}
			prev = g;
		}
		if (tier_top - bottom.y >= 0.5f) {
			Dictionary t;
			t["top"] = tier_top_p;
			t["bottom"] = bottom;
			t["height"] = tier_top - bottom.y;
			tiers.push_back(t);
		}
	}
	r_fall["tiers"] = tiers;
	r_fall["ledges"] = ledges;
	// Form (the World Waterfall Database's names): free of the face - plunge; several drops - tiered; down rock
	// steeper than 60 degrees - horsetail; gentler - cascade.
	const real_t face_slope = span > 0.0 ? height / span : 1e3f;
	String type;
	if (tiers.size() >= 2) {
		type = "tiered";
	} else if (bool(r_fall["free_fall"])) {
		type = "plunge";
	} else if (face_slope >= 1.73f) {
		type = "horsetail";
	} else {
		type = "cascade";
	}
	r_fall["type"] = type;
	r_fall["power"] = 1000.0f * 9.81f * discharge * height;
	// Impact speed. A falling sheet breaks up after L_b = 6 q^0.32 m (Horeni 1956, q in m2/s per metre of lip); past
	// that it falls as drops and blobs that approach their terminal speed (about 9 m/s for drops of 3 mm and more,
	// Gunn and Kinzer 1949) over a drag length v_t^2 / g. impact_speed_free is the drag-free sqrt(v0^2 + 2 g H).
	const real_t qw = MAX(discharge / lw, real_t(1e-4));
	const real_t lb = 6.0f * TerrainDMath::pow(qw, real_t(0.32));
	const real_t vfree = Math::sqrt(p_v0 * p_v0 + 2.0f * 9.81f * height);
	const real_t vt = 9.0f;
	real_t vimp = vfree;
	if (height > lb) {
		const real_t vb = Math::sqrt(p_v0 * p_v0 + 2.0f * 9.81f * lb);
		vimp = vt + (MAX(vb, vt) - vt) * TerrainDMath::exp(-(height - lb) / (vt * vt / 9.81f));
	}
	r_fall["breakup_length"] = lb;
	r_fall["impact_speed"] = MIN(vimp, vfree);
	r_fall["impact_speed_free"] = vfree;
	PackedFloat32Array months;
	for (int m = 0; m < 12; m++) {
		months.push_back(_flow(p_cells[p_k], m));
	}
	r_fall["discharge_months"] = months;
	// The plunge pool baked for this fall (none where it lands in a lake or the sea): centre on the floor, radius,
	// depth below the foot, and the level it holds water to (the lowest point of its rim).
	const Vector3 origin = _cell_position(p_cells[p_k]);
	for (const PlungePool &pl : pools) {
		if (pl.top.distance_to(Vector2(origin.x, origin.z)) < 0.5f * result_cell) {
			// The water spills over the lowest point of the rim's crest: the highest ground along each radius
			// from the edge of the hole out over the tail bar, lowest over all directions.
			real_t level = 1e30f;
			for (int i = 0; i < 32; i++) {
				const real_t an = Math::TAU * real_t(i) / 32.0f;
				real_t crest = -1e30f;
				for (int j = 0; j <= 8; j++) {
					const real_t rr = pl.radius * (0.9f + (POOL_BAR - 0.9f) * real_t(j) / 8.0f);
					const real_t gh = _ground(pl.center.x + TerrainDMath::cos(an) * rr, pl.center.y + TerrainDMath::sin(an) * rr);
					if (Math::is_finite(gh)) {
						crest = MAX(crest, gh);
					}
				}
				level = MIN(level, crest);
			}
			r_fall["pool_center"] = Vector3(pl.center.x, _ground(pl.center.x, pl.center.y), pl.center.y);
			r_fall["pool_radius"] = pl.radius;
			r_fall["pool_depth"] = MAX(level - _ground(pl.center.x, pl.center.y), real_t(0.0));
			r_fall["pool_level"] = level;
			break;
		}
	}
	// Where the fall lands: "pool", "lake" or "sea" (a fall into standing water gets no pool of its own).
	const int wb = water_body.size() == uint32_t(nx * ny) ? water_body[p_cells[p_e]] : 0;
	r_fall["lands_in"] = r_fall.has("pool_radius") ? String("pool") : (wb == 1 ? String("sea") : (wb >= 2 ? String("lake") : String("ground")));
}

/* Rain and snowmelt (terrain_runoff.h; docs/ideas/terrain-generation.md "Rain and snowmelt feed the rivers") */

namespace {
constexpr int RUNOFF_STRIDE = 28; // 12 runoff, 12 snow, precipitation, shortwave, winter shortwave, surface
constexpr int RUNOFF_MIN_CELLS = 8;
} // namespace

// The climate on a coarse grid of the result (about the recipe's sun_cell), the sea as water, then each cell's
// monthly water balance.
void TerrainGenerator3D::_bake_runoff(const LocalVector<uint8_t> &p_sea) {
	{
		MutexLock lock(spring_mutex);
		spring_cache_valid = false;
	}
	runoff_fields.clear();
	runoff_n = 0;
	runoff_mean = 0.0;
	runoff_msec = 0.0;
	flow_index.clear();
	flows.clear();
	if (climate_recipe.is_null() || nx < 2 || ny < 2) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const TerrainClimate::Params &cp = climate_recipe->get_params();
	const int f = MAX(1, int(Math::round(climate_recipe->get_sun_cell() / cell_size)));
	const int N = MAX((nx + f - 1) / f, (ny + f - 1) / f);
	const float cell = float(cell_size) * f;
	std::vector<float> surf(N * N);
	std::vector<uint8_t> sea(N * N);
	for (int cz = 0; cz < N; cz++) {
		for (int cx = 0; cx < N; cx++) {
			double sum = 0.0;
			int count = 0, wet = 0;
			for (int z = cz * f; z < (cz + 1) * f; z++) {
				for (int x = cx * f; x < (cx + 1) * f; x++) {
					const int i = MIN(z, ny - 1) * nx + MIN(x, nx - 1);
					const bool s = p_sea.size() == uint32_t(nx * ny) && p_sea[i];
					sum += s ? MAX(heights[i], result_min) : heights[i];
					wet += s ? 1 : 0;
					count++;
				}
			}
			surf[cz * N + cx] = float(sum / count);
			sea[cz * N + cx] = 2 * wet > count;
		}
	}
	std::vector<float> precip(N * N), sw(N * N), sww(N * N), sky(N * N), hz;
	TerrainClimate::precipitation_on(cp, surf.data(), N, cell, climate_recipe->get_precipitation_cell(), precip.data());
	TerrainClimate::horizons(cp, surf.data(), N, cell, hz);
	TerrainClimate::shortwave(cp, surf.data(), N, cell, hz, sw.data(), sww.data(), sky.data());
	runoff_fields.resize(N * N * RUNOFF_STRIDE);
	float *rf = runoff_fields.ptr();
	TerrainClimate::parallel_for(N, [&](int z) {
		for (int x = 0; x < N; x++) {
			const int c = z * N + x;
			float *o = rf + c * RUNOFF_STRIDE;
			TerrainRunoff::Cell b;
			if (sea[c]) {
				for (int m = 0; m < 12; m++) {
					b.runoff[m] = 0.0f;
					b.snow[m] = 0.0f;
				}
			} else {
				TerrainRunoff::balance(cp, surf[c], precip[c], sw[c], sww[c], -1.0f, b);
			}
			for (int m = 0; m < 12; m++) {
				o[m] = b.runoff[m];
				o[12 + m] = b.snow[m];
			}
			o[24] = precip[c];
			o[25] = sw[c];
			o[26] = sww[c];
			o[27] = surf[c];
		}
	});
	double sum = 0.0;
	int land = 0;
	for (int c = 0; c < N * N; c++) {
		if (!sea[c]) {
			for (int m = 0; m < 12; m++) {
				sum += rf[c * RUNOFF_STRIDE + m];
			}
			land++;
		}
	}
	runoff_mean = land > 0 ? sum / land : 0.0;
	runoff_n = N;
	runoff_f = f;
	runoff_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
}

// Bilinear between coarse cell centres (field 0..RUNOFF_STRIDE-1).
float TerrainGenerator3D::_runoff_sample(int p_field, real_t p_x, real_t p_z) const {
	if (runoff_n <= 0) {
		return 0.0f;
	}
	const int N = runoff_n;
	const real_t half = 0.5 * (runoff_f - 1);
	const real_t gx = CLAMP(((p_x - result_rect.position.x) / result_cell - half) / runoff_f, real_t(0.0), real_t(N - 1));
	const real_t gz = CLAMP(((p_z - result_rect.position.y) / result_cell - half) / runoff_f, real_t(0.0), real_t(N - 1));
	const int x0 = MIN(int(gx), N - 1), z0 = MIN(int(gz), N - 1);
	const int x1 = MIN(x0 + 1, N - 1), z1 = MIN(z0 + 1, N - 1);
	const float fx = float(gx - x0), fz = float(gz - z0);
	auto at = [&](int x, int z) { return runoff_fields[(z * N + x) * RUNOFF_STRIDE + p_field]; };
	return Math::lerp(Math::lerp(at(x0, z0), at(x1, z0), fx), Math::lerp(at(x0, z1), at(x1, z1), fx), fz);
}

// Each month's runoff accumulated down the rivers' routing (lake cells drain to their outlets and lose their open
// water evaporation; the sea takes everything). Channel cells keep their twelve monthly discharges.
void TerrainGenerator3D::_route_runoff(const LocalVector<int32_t> &p_receivers, const LocalVector<int32_t> &p_order) {
	flow_index.clear();
	flows.clear();
	if (runoff_n <= 0) {
		return;
	}
	const int n = nx * ny;
	const double ca = double(cell_size) * cell_size;
	flow_index.resize(n);
	int kept = 0;
	for (int i = 0; i < n; i++) {
		flow_index[i] = river_area[i] >= RUNOFF_MIN_CELLS * ca ? kept++ : -1;
	}
	flows.resize(kept * 12);
	// Lake cells: open water (rain and melt less the lake's evaporation), at the lake's level.
	const TerrainClimate::Params &cp = climate_recipe->get_params();
	LocalVector<int32_t> lake_cells;
	for (int i = 0; i < n; i++) {
		if (water_body.size() == uint32_t(n) && water_body[i] >= 2) {
			lake_cells.push_back(i);
		}
	}
	LocalVector<float> lake_runoff;
	lake_runoff.resize(lake_cells.size() * 12);
	TerrainClimate::parallel_for(int(lake_cells.size()), [&](int k) {
		const int i = lake_cells[k];
		const Vector3 p = _cell_position(i);
		TerrainRunoff::Cell b;
		TerrainRunoff::balance(cp, lake_info[water_body[i] - 2].level, _runoff_sample(24, p.x, p.z), _runoff_sample(25, p.x, p.z), _runoff_sample(26, p.x, p.z), float(lake_evaporation), b);
		for (int m = 0; m < 12; m++) {
			lake_runoff[k * 12 + m] = b.runoff[m];
		}
	});
	LocalVector<int32_t> lake_slot;
	lake_slot.resize(n);
	for (int i = 0; i < n; i++) {
		lake_slot[i] = -1;
	}
	for (uint32_t k = 0; k < lake_cells.size(); k++) {
		lake_slot[lake_cells[k]] = int32_t(k);
	}
	LocalVector<double> acc;
	acc.resize(n);
	for (int m = 0; m < 12; m++) {
		const double to_flow = 1.0e-3 * ca / (TerrainRunoff::DAYS[m] * 86400.0);
		TerrainClimate::parallel_for(ny, [&](int z) {
			for (int x = 0; x < nx; x++) {
				const int i = z * nx + x;
				const int32_t b = water_body.size() == uint32_t(n) ? water_body[i] : 0;
				double mm;
				if (b == 1) {
					mm = 0.0;
				} else if (b >= 2) {
					mm = lake_runoff[lake_slot[i] * 12 + m];
				} else {
					const Vector3 p = _cell_position(i);
					mm = _runoff_sample(m, p.x, p.z);
				}
				// Land beyond the map draining in here gets the same rain and melt as the node it enters at.
				acc[i] = mm * to_flow * (inflow_cells.is_empty() ? 1.0 : 1.0 + double(inflow_cells[i]) / ca);
			}
		});
		for (uint32_t q = 0; q < p_order.size(); q++) {
			const int32_t i = p_order[q];
			const int32_t r = p_receivers[i];
			if (r != i) {
				acc[r] += acc[i];
			}
		}
		for (int i = 0; i < n; i++) {
			if (flow_index[i] >= 0) {
				flows[flow_index[i] * 12 + m] = float(MAX(acc[i], 0.0));
			}
		}
	}
}

// Discharge (m^3/s) of a cell in a month (-1: the annual mean). Without a climate, river_runoff times the area.
float TerrainGenerator3D::_flow(int p_cell, int p_month) const {
	if (p_cell < 0 || p_cell >= int(river_area.size())) {
		return 0.0f;
	}
	if (flow_index.is_empty()) {
		return float(get_discharge(river_area[p_cell]));
	}
	const int k = flow_index[p_cell];
	if (k < 0) {
		// A small headwater: its own area at the local runoff.
		const Vector3 p = _cell_position(p_cell);
		if (p_month >= 0) {
			return float(MAX(_runoff_sample(p_month, p.x, p.z), 0.0f) * 1.0e-3 * river_area[p_cell] / (TerrainRunoff::DAYS[p_month] * 86400.0));
		}
		float year = 0.0f;
		for (int m = 0; m < 12; m++) {
			year += _runoff_sample(m, p.x, p.z);
		}
		return float(MAX(year, 0.0f) * 1.0e-3 * river_area[p_cell] / 31536000.0);
	}
	if (p_month >= 0) {
		return flows[k * 12 + p_month];
	}
	double sum = 0.0;
	for (int m = 0; m < 12; m++) {
		sum += double(flows[k * 12 + m]) * TerrainRunoff::DAYS[m];
	}
	return float(sum / 365.0);
}

real_t TerrainGenerator3D::get_runoff_at(const Vector3 &p_global_position, int p_month) const {
	if (runoff_n <= 0) {
		return p_month < 0 ? river_runoff : river_runoff * TerrainRunoff::DAYS[CLAMP(p_month, 0, 11)] / 365.0;
	}
	if (p_month >= 0) {
		return _runoff_sample(CLAMP(p_month, 0, 11), p_global_position.x, p_global_position.z);
	}
	real_t year = 0.0;
	for (int m = 0; m < 12; m++) {
		year += _runoff_sample(m, p_global_position.x, p_global_position.z);
	}
	return year;
}

real_t TerrainGenerator3D::get_snow_water_at(const Vector3 &p_global_position, int p_month) const {
	if (runoff_n <= 0) {
		return 0.0;
	}
	return MAX(_runoff_sample(12 + CLAMP(p_month, 0, 11), p_global_position.x, p_global_position.z), 0.0f);
}

real_t TerrainGenerator3D::get_discharge_at(const Vector3 &p_global_position, int p_month) const {
	if (nx < 2 || river_area.size() != uint32_t(nx * ny)) {
		return 0.0;
	}
	const int x = CLAMP(int(Math::round((p_global_position.x - result_rect.position.x) / result_cell)), 0, nx - 1);
	const int z = CLAMP(int(Math::round((p_global_position.z - result_rect.position.y) / result_cell)), 0, ny - 1);
	return _flow(z * nx + x, CLAMP(p_month, -1, 11));
}

Color TerrainGenerator3D::get_geology_at(const Vector3 &p_global_position) const {
	const real_t a = _sample(drainage, p_global_position.x, p_global_position.z);
	return Color(get_soil_depth(p_global_position), get_rock_exposure(p_global_position), get_talus(p_global_position), TerrainDMath::log10(double(MAX(a, real_t(1.0)))));
}

Color TerrainGenerator3D::get_material_geology_at(const Vector3 &p_global_position) const {
	const real_t x = p_global_position.x;
	const real_t z = p_global_position.z;
	const float s = _sample(soil, x, z);
	if (Math::is_nan(s)) {
		return Color(Math::NaN, 0, 0, 0);
	}
	auto opt = [&](const LocalVector<float> &p_grid) -> float {
		const float v = p_grid.size() == uint32_t(nx * ny) ? _sample(p_grid, x, z) : 0.0f;
		return Math::is_nan(v) ? 0.0f : v;
	};
	// As get_geology_image(), sampled at the point.
	const float sand = MAX(MAX(MAX(opt(beach), opt(dune_cover)), opt(sea_cover)), get_dune_cover_at(x, z));
	const float till = CLAMP(opt(till_cover) / 2.0f, 0.0f, 1.0f);
	const float t = opt(talus);
	// The soil depth is never negative: the cubic sample overshoots below 0 beside a deep fill, which read as sand.
	return Color(sand > 0.0f ? -sand : MAX(s, 0.0f), opt(rock), till > t ? -till : t, float(TerrainDMath::log10(MAX(double(opt(drainage)), 1.0))));
}

// RGBA float: soil depth (m), rock exposure, talus (or -1..0 moraine till), log10 drainage area (m^2).
Ref<Image> TerrainGenerator3D::get_geology_image() const {
	const int n = nx * ny;
	if (nx <= 0 || soil.size() != uint32_t(n)) {
		return Ref<Image>();
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * 4 * sizeof(float));
	float *w = reinterpret_cast<float *>(bytes.ptrw());
	for (int i = 0; i < n; i++) {
		// Sand where the coast made a beach, as a negative soil depth (-1 on the beach face, fading to 0 behind it),
		// so materials put sand on beaches and not on every low coastal plain.
		// Dune sand counts as beach sand.
		const float sand = MAX(MAX(beach.size() == uint32_t(n) ? beach[i] : 0.0f, dune_cover.size() == uint32_t(n) ? dune_cover[i] : 0.0f), sea_cover.size() == uint32_t(n) ? sea_cover[i] : 0.0f);
		w[i * 4 + 0] = sand > 0.0f ? -sand : soil[i];
		w[i * 4 + 1] = rock[i];
		// Moraine till (moraine_age) as a negative talus, -1..0, where it is more than the scree: unsorted stony
		// debris under a thin soil, which the material shows as soil with stones through it.
		const float till = till_cover.size() == uint32_t(n) ? CLAMP(till_cover[i] / 2.0f, 0.0f, 1.0f) : 0.0f;
		w[i * 4 + 2] = till > talus[i] ? -till : talus[i];
		w[i * 4 + 3] = float(TerrainDMath::log10(MAX(double(drainage[i]), 1.0)));
	}
	return Image::create_from_data(nx, ny, false, Image::FORMAT_RGBAF, bytes);
}

// Loose sand depth (m) at a point on the dune belts and sand seas: the dunes' and the sea's sand over the ground
// they were grown on; -1 off them (no dune field there, so beaches and bare ground are not read as thin sand).
real_t TerrainGenerator3D::get_sand_depth_at(const Vector3 &p_global_position) const {
	const real_t x = p_global_position.x;
	const real_t z = p_global_position.z;
	float depth = 0.0f;
	bool field = false;
	if (!dune_sand.is_empty()) {
		const float d = _dune_sample(dune_sand, x, z);
		depth += MAX(d, 0.0f);
		field = field || d > 0.01f;
	}
	if (!sea_sand.is_empty()) {
		depth += MAX(_sea_sample(x, z), 0.0f);
	}
	if (!field && nx > 1 && sea_cover.size() == uint32_t(nx * ny)) {
		field = _sample(sea_cover, x, z) > 0.0f;
	}
	if (!field && nx > 1 && dune_cover.size() == uint32_t(nx * ny)) {
		field = _sample(dune_cover, x, z) > 0.0f;
	}
	return field ? depth : real_t(-1.0);
}

// Interdune floors (docs/ideas/sand.md, "Dune-scale tone"): the low ground between dunes, where the wind deflates the
// fine sand and leaves a coarse lag (Lancaster 1995). Read from the sand's depth against the deepest sand within about
// 50 m (the dunes round it): under a fifth of it is floor, over two fifths dune; a thin sand sheet with no dunes counts
// as floor where it is under a few metres. 0..1, -1 off the dune fields.
void TerrainGenerator3D::_bake_sand_interdune() {
	sand_interdune_dirty = false;
	sand_interdune.clear();
	if (nx < 2 || ny < 2 || (dune_sand.is_empty() && sea_sand.is_empty())) {
		sand_interdune_texture.unref();
		return;
	}
	const int n = nx * ny;
	LocalVector<float> depth;
	depth.resize(n);
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			const Vector3 p(result_rect.position.x + x * result_cell, 0.0, result_rect.position.y + z * result_cell);
			depth[z * nx + x] = float(get_sand_depth_at(p));
		}
	}
	// The local maximum: a separable square max filter, about 50 m each way.
	const int rad = MAX(1, int(Math::ceil(50.0 / MAX(double(result_cell), 0.5))));
	LocalVector<float> mx, tmp;
	mx.resize(n);
	tmp.resize(n);
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			float m = 0.0f;
			for (int k = MAX(0, x - rad); k <= MIN(nx - 1, x + rad); k++) {
				m = MAX(m, depth[z * nx + k]);
			}
			tmp[z * nx + x] = m;
		}
	}
	for (int z = 0; z < ny; z++) {
		for (int x = 0; x < nx; x++) {
			float m = 0.0f;
			for (int k = MAX(0, z - rad); k <= MIN(ny - 1, z + rad); k++) {
				m = MAX(m, tmp[k * nx + x]);
			}
			mx[z * nx + x] = m;
		}
	}
	sand_interdune.resize(n);
	Vector<uint8_t> bytes;
	bytes.resize(n * sizeof(float));
	float *w = reinterpret_cast<float *>(bytes.ptrw());
	for (int i = 0; i < n; i++) {
		const float d = depth[i];
		float v = -1.0f;
		if (d >= 0.0f) {
			const float rel = d / MAX(mx[i], 1.0f);
			const float floor = 1.0f - float(Math::smoothstep(0.2, 0.4, double(rel)));
			const float sheet = 1.0f - float(Math::smoothstep(0.3, 3.0, double(d)));
			v = MAX(floor, sheet);
		}
		sand_interdune[i] = v;
		w[i] = v;
	}
	const Ref<Image> img = Image::create_from_data(nx, ny, false, Image::FORMAT_RF, bytes);
	if (sand_interdune_texture.is_valid() && sand_interdune_texture->get_width() == nx && sand_interdune_texture->get_height() == ny) {
		sand_interdune_texture->update(img);
	} else {
		sand_interdune_texture = ImageTexture::create_from_image(img);
	}
}

real_t TerrainGenerator3D::get_sand_interdune_at(const Vector3 &p_global_position) const {
	if (sand_interdune_dirty) {
		const_cast<TerrainGenerator3D *>(this)->_bake_sand_interdune();
	}
	if (nx < 2 || sand_interdune.size() != uint32_t(nx * ny)) {
		return -1.0;
	}
	// Nearest node's field membership, so the bilinear blend never mixes a -1 into a share.
	const int xi = CLAMP(int(Math::round((p_global_position.x - result_rect.position.x) / result_cell)), 0, nx - 1);
	const int zi = CLAMP(int(Math::round((p_global_position.z - result_rect.position.y) / result_cell)), 0, ny - 1);
	if (sand_interdune[zi * nx + xi] < 0.0f) {
		return -1.0;
	}
	return MAX(_sample(sand_interdune, p_global_position.x, p_global_position.z), 0.0f);
}

void TerrainGenerator3D::_bake_tile_flow_texture() {
	const int n = tile_nx * tile_nz;
	if (tile_flow.size() != uint32_t(n) || n <= 0 || tile_nx > 16384 || tile_nz > 16384) {
		tile_flow_texture.unref();
		return;
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * 2 * sizeof(uint16_t));
	uint16_t *w = reinterpret_cast<uint16_t *>(bytes.ptrw());
	for (int i = 0; i < n; i++) {
		w[i * 2 + 0] = Math::make_half_float(MIN(tile_flow[i], 60000.0f));
		w[i * 2 + 1] = Math::make_half_float(CLAMP(tile_deposit[i], 0.0f, 1000.0f));
	}
	const Ref<Image> img = Image::create_from_data(tile_nx, tile_nz, false, Image::FORMAT_RGH, bytes);
	if (tile_flow_texture.is_valid() && tile_flow_texture->get_width() == tile_nx && tile_flow_texture->get_height() == tile_nz) {
		tile_flow_texture->update(img);
	} else {
		tile_flow_texture = ImageTexture::create_from_image(img);
	}
}

// The dunes' loose sand share at a point, at the dune grid's own spacing: full where it lies 20 cm or more (as
// dune_cover); 0 off the dune grid.
float TerrainGenerator3D::get_dune_cover_at(real_t p_x, real_t p_z) const {
	if (dune_sand.is_empty()) {
		return 0.0f;
	}
	return CLAMP(_dune_sample(dune_sand, p_x, p_z) / 0.2f, 0.0f, 1.0f);
}

// dune_cover on the dune grid for the materials (terrain_geology() takes the larger sand share of it and the
// geology map), every node or every few where the grid is over 8192 a side (GPU texture limits).
void TerrainGenerator3D::_bake_dune_cover_map() {
	dune_cover_dirty = false;
	if (dune_sand.is_empty() || dune_nx < 2 || dune_nz < 2) {
		// A 1x1 blank, so the materials' global sampler always has a texture; the zero rect keeps it unread.
		Vector<uint8_t> one;
		one.push_back(0);
		dune_cover_texture = ImageTexture::create_from_image(Image::create_from_data(1, 1, false, Image::FORMAT_L8, one));
		dune_cover_rect = Vector4();
		return;
	}
	const int step = MAX(int(Math::ceil(real_t(MAX(dune_nx, dune_nz)) / 8192.0)), 1);
	const int w = (dune_nx - 1) / step + 1, h = (dune_nz - 1) / step + 1;
	Vector<uint8_t> bytes;
	bytes.resize(w * h);
	uint8_t *o = bytes.ptrw();
	for (int z = 0; z < h; z++) {
		for (int x = 0; x < w; x++) {
			const float d = dune_sand[(z * step) * dune_nx + x * step];
			o[z * w + x] = uint8_t(Math::round(CLAMP(d / 0.2f, 0.0f, 1.0f) * 255.0f));
		}
	}
	Ref<Image> img = Image::create_from_data(w, h, false, Image::FORMAT_L8, bytes);
	if (dune_cover_texture.is_valid() && dune_cover_texture->get_width() == w && dune_cover_texture->get_height() == h) {
		dune_cover_texture->update(img);
	} else {
		dune_cover_texture = ImageTexture::create_from_image(img);
	}
	dune_cover_rect = Vector4(dune_origin.x, dune_origin.y, (w - 1) * step * dune_grid_cell, (h - 1) * step * dune_grid_cell);
}

void TerrainGenerator3D::_publish_globals() {
	if (!publish_shader_globals || geology_texture.is_null() || !is_inside_tree() || !nest_parent.is_empty()) {
		return; // a nest's ground is read through its parent, whose maps the materials keep
	}
	if (sand_interdune_dirty) {
		_bake_sand_interdune();
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	static HashSet<StringName> added;
	auto set_global = [&](const StringName &p_name, const Variant &p_value, RSE::GlobalShaderParameterType p_type) {
		if (!added.has(p_name) && !ProjectSettings::get_singleton()->has_setting("shader_globals/" + String(p_name))) {
			added.insert(p_name);
			rs->global_shader_parameter_add(p_name, p_type, p_value);
			return;
		}
		rs->global_shader_parameter_set(p_name, p_value);
	};
	auto set_rect = [&](const StringName &p_name, const Vector4 &p_value) {
		set_global(p_name, p_value, RSE::GLOBAL_VAR_TYPE_VEC4);
		published_rects.insert(p_name);
	};
	globals_owner = get_instance_id();
	// The texels are grid nodes: the rectangle runs from the first node centre to the last.
	const Rect2 &r = result_rect;
	set_global("terrain_geology_map", geology_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
	set_rect("terrain_geology_rect", Vector4(r.position.x, r.position.y, (nx - 1) * result_cell, (ny - 1) * result_cell));
	// The dunes' sand share on their own grid; a zero rect switches it off.
	if (dune_cover_dirty) {
		_bake_dune_cover_map();
	}
	set_global("terrain_dune_cover_map", dune_cover_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
	set_rect("terrain_dune_cover_rect", dune_cover_rect);
	// Loose sand depth on the dune fields (the materials' dune-scale tone); a zero rect switches it off.
	if (sand_interdune_texture.is_valid()) {
		set_global("terrain_sand_interdune_map", sand_interdune_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		set_rect("terrain_sand_interdune_rect", Vector4(r.position.x, r.position.y, (nx - 1) * result_cell, (ny - 1) * result_cell));
		const Vector2 sw = get_sand_wind_direction();
		set_global("terrain_sand_wind", Vector4(sw.x, sw.y, 0.0, 0.0), RSE::GLOBAL_VAR_TYPE_VEC4);
	} else {
		set_rect("terrain_sand_interdune_rect", Vector4());
	}
	if (detail_keep_texture.is_valid()) {
		set_global("terrain_detail_keep_map", detail_keep_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
	}
	// The droplet erosion's flow and deposits (rills and gullies in the material); a zero rect switches it off.
	if (tile_flow_texture.is_valid()) {
		set_global("terrain_tile_flow_map", tile_flow_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		set_rect("terrain_tile_flow_rect", Vector4(r.position.x, r.position.y, (tile_nx - 1) * tile_cell, (tile_nz - 1) * tile_cell));
	} else {
		set_rect("terrain_tile_flow_rect", Vector4());
	}
	// Ice-worn rock for the detail normal; a zero rect switches it off.
	if (ice_flow_texture.is_valid()) {
		set_global("terrain_ice_flow", ice_flow_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		set_rect("terrain_ice_flow_rect", Vector4(r.position.x, r.position.y, (nx - 1) * result_cell, (ny - 1) * result_cell));
	} else {
		set_rect("terrain_ice_flow_rect", Vector4());
	}
	if (spray_texture.is_valid()) {
		set_global("terrain_spray_potential", spray_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		// The whole map, or on a large world the window round the camera (0 outside the rect).
		set_rect("terrain_spray_rect", Vector4(r.position.x + spray_win_x0 * spray_cell, r.position.y + spray_win_z0 * spray_cell, (spray_win_nx - 1) * spray_cell, (spray_win_nz - 1) * spray_cell));
	}
	// Sky occlusion for the ground's ambient light; a zero rect switches it off.
	if (sky_texture.is_valid()) {
		set_global("terrain_sky_map", sky_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2DARRAY);
		set_rect("terrain_sky_rect", Vector4(r.position.x, r.position.y, (sky_nx - 1) * sky_grid_cell, (sky_ny - 1) * sky_grid_cell));
		set_global("terrain_sky_full", Vector4(sky_full[0], sky_full[1], sky_full[2], sky_full[3]), RSE::GLOBAL_VAR_TYPE_VEC4);
		set_global("terrain_sky_full2", Vector4(sky_full[4], sky_full[5], sky_full[6], sky_full[7]), RSE::GLOBAL_VAR_TYPE_VEC4);
		set_global("terrain_sky_full3", sky_full[8], RSE::GLOBAL_VAR_TYPE_FLOAT);
		set_global("terrain_sky_below", sky_below, RSE::GLOBAL_VAR_TYPE_FLOAT);
		set_global("terrain_ground_albedo", ground_albedo_texture.is_valid() ? ground_albedo_texture->get_rid() : RID(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
	} else {
		set_rect("terrain_sky_rect", Vector4());
	}
	// The fine window round the camera on a large world; a zero rect switches it off.
	const Rect2 near_rect = _sky_near_rect();
	if (sky_texture.is_valid() && sky_near_texture.is_valid() && near_rect.size.x > 0.0) {
		set_global("terrain_sky_near_map", sky_near_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2DARRAY);
		set_rect("terrain_sky_near_rect", Vector4(near_rect.position.x, near_rect.position.y, near_rect.size.x, near_rect.size.y));
		set_global("terrain_sky_near_grid", Vector4(r.position.x, r.position.y, sky_cell, SKY_WINDOW * SKY_TILE), RSE::GLOBAL_VAR_TYPE_VEC4);
	} else {
		set_rect("terrain_sky_near_rect", Vector4());
	}
	// Far sun shadows; a zero size switches them off.
	if (sun_horizon_texture.is_valid() && sun_shadows) {
		set_global("terrain_sun_horizon_map", sun_horizon_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		set_global("terrain_sun_horizon_frame", sun_horizon_frame, RSE::GLOBAL_VAR_TYPE_VEC4);
		set_rect("terrain_sun_horizon_size", sun_horizon_size);
	} else {
		set_rect("terrain_sun_horizon_size", Vector4());
	}
	// Their fine window round the camera on a large world; a zero size switches it off.
	if (sun_near_texture.is_valid() && sun_shadows && sun_shadow_window && sky_near && sun_near_size.z > 0.0) {
		set_global("terrain_sun_near_map", sun_near_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		set_global("terrain_sun_near_frame", sun_near_frame, RSE::GLOBAL_VAR_TYPE_VEC4);
		set_rect("terrain_sun_near_size", sun_near_size);
	} else {
		set_rect("terrain_sun_near_size", Vector4());
	}
}

/* Boulders below cliffs (docs/ideas/terrain-generation.md, "Rocks below cliffs") */

namespace {
inline uint32_t boulder_hash(uint32_t p_a, uint32_t p_b, uint32_t p_c) {
	uint32_t h = p_a * 0x9E3779B1u ^ (p_b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (p_c + 0x165667B1u) * 0xC2B2AE35u;
	h ^= h >> 16;
	h *= 0x7FEB352Du;
	h ^= h >> 15;
	h *= 0x846CA68Bu;
	h ^= h >> 16;
	return h;
}
inline real_t boulder_unit(uint32_t p_h) {
	return real_t(p_h >> 8) / real_t(16777216.0);
}
} // namespace

// Blocks that fell off the cliffs and where they came to rest: each rock cell steeper than 45 degrees sheds blocks in
// proportion to its exposed face; each block rolls down the steepest way until its travel angle (from where it left
// the face) drops below the shadow angle (27.5 degrees at the least, Evans and Hungr 1993), larger blocks running
// further (fall sorting, Kirkby and Statham 1975). Sizes follow a power law (Pareto, exponent 2.5) from 0.25 to 3 m
// in radius. Deterministic for the seed; returns (x, ground y, z, radius) for blocks resting inside p_rect.
PackedVector4Array TerrainGenerator3D::get_boulders(const Rect2 &p_rect, real_t p_density) const {
	PackedVector4Array out;
	const int n = nx * ny;
	if (n <= 0 || heights.size() != uint32_t(n) || p_density <= 0.0) {
		return out;
	}
	const real_t margin = 400.0;
	const Rect2 src = p_rect.grow(margin);
	const int x0 = CLAMP(int(Math::floor((src.position.x - result_rect.position.x) / result_cell)), 1, nx - 2);
	const int x1 = CLAMP(int(Math::ceil((src.position.x + src.size.x - result_rect.position.x) / result_cell)), 1, nx - 2);
	const int z0 = CLAMP(int(Math::floor((src.position.y - result_rect.position.y) / result_cell)), 1, ny - 2);
	const int z1 = CLAMP(int(Math::ceil((src.position.y + src.size.y - result_rect.position.y) / result_cell)), 1, ny - 2);
	const bool has_rock = rock.size() == uint32_t(n);
	const bool has_water = water_body.size() == uint32_t(n);
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			const int i = z * nx + x;
			const real_t gx = (heights[i + 1] - heights[i - 1]) / (2.0f * result_cell);
			const real_t gz = (heights[i + nx] - heights[i - nx]) / (2.0f * result_cell);
			const real_t slope = Math::sqrt(gx * gx + gz * gz);
			const real_t rk = has_rock ? rock[i] : real_t(slope > 1.0f ? 1.0f : 0.0f);
			if (slope < 1.0f || rk < 0.3f || (has_water && water_body[i] != 0)) {
				continue;
			}
			// Face area in the cell times exposure; about one block per 150 m2 of bare face at density 1.
			const real_t face = result_cell * result_cell * Math::sqrt(1.0f + slope * slope) * rk;
			const real_t want = face / 150.0f * p_density;
			int count = int(want);
			if (boulder_unit(boulder_hash(uint32_t(seed), uint32_t(i), 9999u)) < want - count) {
				count++;
			}
			for (int b = 0; b < count; b++) {
				const uint32_t h0 = boulder_hash(uint32_t(seed), uint32_t(i), uint32_t(b) * 4u);
				const real_t u1 = boulder_unit(h0);
				const real_t u2 = boulder_unit(boulder_hash(uint32_t(seed), uint32_t(i), uint32_t(b) * 4u + 1u));
				const real_t u3 = boulder_unit(boulder_hash(uint32_t(seed), uint32_t(i), uint32_t(b) * 4u + 2u));
				const real_t u4 = boulder_unit(boulder_hash(uint32_t(seed), uint32_t(i), uint32_t(b) * 4u + 3u));
				// Pareto radius, alpha 2.5, 0.25 .. 3 m.
				const real_t radius = MIN(real_t(0.25) * TerrainDMath::pow(1.0f - u3 * 0.999f, real_t(-1.0 / 2.5)), real_t(3.0));
				const real_t shadow = Math::deg_to_rad(real_t(27.5) + real_t(6.0) * u4 - real_t(2.0) * (radius - 0.25f));
				const real_t tan_shadow = TerrainDMath::tan(MAX(shadow, Math::deg_to_rad(real_t(22.0))));
				const Vector3 c = _cell_position(i);
				Vector2 p(c.x + (u1 - 0.5f) * result_cell, c.z + (u2 - 0.5f) * result_cell);
				// The run-out follows the grid's surface (bilinear; the 1 m detail only steers a block locally), in 3 m
				// steps; the resting height comes from the full ground.
				auto surf = [&](real_t px, real_t pz) { return real_t(_sample(heights, px, pz)); };
				const real_t start = surf(p.x, p.y);
				real_t travelled = 0.0;
				real_t h = start;
				bool lost = false;
				for (int step = 0; step < 200; step++) {
					const real_t e = 4.0;
					const Vector2 grad((surf(p.x + e, p.y) - surf(p.x - e, p.y)) / (2.0f * e), (surf(p.x, p.y + e) - surf(p.x, p.y - e)) / (2.0f * e));
					const real_t gl = grad.length();
					if (gl < 1e-3f) {
						break;
					}
					// Blocks bounce and spin off the fall line: up to 35 degrees either side each step, so they fan out
					// over the talus instead of all funnelling into the gully below.
					const real_t jit = (boulder_unit(boulder_hash(h0, uint32_t(step), 77u)) - 0.5f) * Math::deg_to_rad(real_t(70.0));
					const Vector2 np = p - (grad / gl).rotated(jit) * 3.0f;
					const real_t nh = surf(np.x, np.y);
					if (!Math::is_finite(nh) || nh >= h) {
						break;
					}
					travelled += 3.0f;
					p = np;
					h = nh;
					// Rest once the line from the release point dips under the shadow angle and the ground has eased.
					if ((start - h) < tan_shadow * travelled && gl < 0.75f) {
						break;
					}
					const int ci = CLAMP(int(Math::round((p.y - result_rect.position.y) / result_cell)), 0, ny - 1) * nx + CLAMP(int(Math::round((p.x - result_rect.position.x) / result_cell)), 0, nx - 1);
					if (has_water && water_body[ci] != 0) {
						lost = true; // into a lake, the sea or a river's water: out of sight
						break;
					}
				}
				if (lost || travelled < 4.0f || !p_rect.has_point(p)) {
					continue;
				}
				// Blocks that came to rest where dunes or a sand sea now lie are buried: none where the sand stands
				// deeper than half the block (they only stood out of the dunes as stray tops).
				real_t sand = 0.0;
				if (!dune_sand.is_empty()) {
					sand += _dune_sample(dune_sand, p.x, p.y);
				}
				if (!sea_sand.is_empty()) {
					sand += _sea_sample(p.x, p.y) + _nebkha_sample(p.x, p.y);
				}
				if (sand > 0.5f * radius) {
					continue;
				}
				out.push_back(Vector4(p.x, _ground(p.x, p.y) + sand, p.y, radius));
			}
		}
	}
	return out;
}

/* Spray potential (docs/ideas/terrain-generation.md, "Spray potential") */

// The static baseline of where the falls keep the ground wet: each fall sprays from the line its water takes (lip
// to impact) and most from where it lands. Intensity falls off exponentially with distance (as measured around
// plunging jets: dam spillway atomization) over a reach that grows with the fall's power, and fades with height
// above the source (spray settles, it does not climb). Live wetting from wind-blown mist multiplies with it at run
// time; this map only says how much spray a place can get.
void TerrainGenerator3D::_bake_spray(const Rect2 &p_area, bool p_falls_same) {
	if (spray_cell <= 0.0 || nx < 2 || ny < 2) {
		spray.clear();
		spray_block_at.clear();
		spray_falls.clear();
		spray_nx = spray_ny = 0;
		spray_bx = spray_bz = 0;
		spray_win_nx = spray_win_nz = 0;
		spray_texture.unref();
		return;
	}
	const int snx = MAX(2, int(Math::floor((nx - 1) * result_cell / spray_cell)) + 1);
	const int sny = MAX(2, int(Math::floor((ny - 1) * result_cell / spray_cell)) + 1);
	const uint64_t ts0 = OS::get_singleton()->get_ticks_usec();
	if (p_area.has_area() && p_falls_same && snx == spray_nx && sny == spray_ny && _spray_ok()) {
		// A touch-up that left the rivers where they were (a stroke finer than the grid, a brush away from the water):
		// the same falls, and only the cells of those whose reach takes in the changed ground are worked out again
		// (their spray reads the ground's height there). The rest of the map stays as it was.
		const int ax0 = int(Math::floor((p_area.position.x - result_rect.position.x) / spray_cell));
		const int ax1 = int(Math::ceil((p_area.get_end().x - result_rect.position.x) / spray_cell));
		const int az0 = int(Math::floor((p_area.position.y - result_rect.position.y) / spray_cell));
		const int az1 = int(Math::ceil((p_area.get_end().y - result_rect.position.y) / spray_cell));
		int x0 = INT_MAX, x1 = INT_MIN, z0 = INT_MAX, z1 = INT_MIN;
		for (SprayFall &sf : spray_falls) {
			if (sf.x1 < ax0 || sf.x0 > ax1 || sf.z1 < az0 || sf.z0 > az1) {
				continue;
			}
			sf.top.y = _ground(sf.top.x, sf.top.z); // the lip on the ground, as get_waterfalls() reads it
			x0 = MIN(x0, sf.x0);
			x1 = MAX(x1, sf.x1);
			z0 = MIN(z0, sf.z0);
			z1 = MAX(z1, sf.z1);
		}
		if (x1 < x0) {
			print_verbose("TerrainGenerator3D: spray unchanged (no fall reaches the touched ground).");
			return;
		}
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				if (float *blk = _spray_block(x, z)) {
					blk[(z % SPRAY_BLOCK) * SPRAY_BLOCK + x % SPRAY_BLOCK] = 0.0f;
				}
			}
		}
		_splat_spray(x0, x1, z0, z1);
		_spray_window_update(Vector3(spray_focus.x, 0.0, spray_focus.y), true);
		print_verbose(vformat("TerrainGenerator3D: spray again over %d x %d cells in %.0f ms.", x1 - x0 + 1, z1 - z0 + 1, (OS::get_singleton()->get_ticks_usec() - ts0) / 1000.0));
		return;
	}
	spray_nx = snx;
	spray_ny = sny;
	spray_bx = (spray_nx + SPRAY_BLOCK - 1) / SPRAY_BLOCK;
	spray_bz = (spray_ny + SPRAY_BLOCK - 1) / SPRAY_BLOCK;
	spray_block_at.resize(spray_bx * spray_bz);
	for (int32_t &b : spray_block_at) {
		b = -1;
	}
	spray.clear();
	// The falls (top, impact, discharge, height): from the world cache when this result was seen before (tracing
	// every fall down its face is most of the pass), keyed by the stored properties and the result.
	LocalVector<double> fall_rows; // 8 a fall
	String falls_key;
	bool falls_cached = false;
	if (cache_stages && WorldCache::is_enabled()) {
		WorldCacheKey key("spray_falls");
		if (key.object(this)) {
			hash_result([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
			falls_key = key.finish();
			Vector<uint8_t> data;
			if (WorldCache::load_any("spray_falls", falls_key, data) && data.size() % (8 * sizeof(double)) == 0) {
				fall_rows.resize(data.size() / sizeof(double));
				memcpy(fall_rows.ptr(), data.ptr(), data.size());
				falls_cached = true;
			}
		}
	}
	if (!falls_cached) {
		const Array falls = get_waterfalls(1.0e4, 4.0);
		fall_rows.resize(falls.size() * 8);
		for (int f = 0; f < falls.size(); f++) {
			const Dictionary w = falls[f];
			const Vector3 top = w["top"];
			const Vector3 impact = w.has("pool_center") ? Vector3(w["pool_center"]) : Vector3(w["bottom"]);
			const double row[8] = { top.x, top.y, top.z, impact.x, impact.y, impact.z, double(real_t(w["discharge"])), double(real_t(w["height"])) };
			memcpy(fall_rows.ptr() + f * 8, row, sizeof(row));
		}
		if (!falls_key.is_empty()) {
			WorldCache::store("spray_falls", falls_key, reinterpret_cast<const uint8_t *>(fall_rows.ptr()), sizeof(double) * fall_rows.size());
		}
	}
	const int fall_count = int(fall_rows.size() / 8);
	const uint64_t ts1 = OS::get_singleton()->get_ticks_usec();
	spray_falls.clear();
	uint64_t box_cells = 0;
	for (int f = 0; f < fall_count; f++) {
		const double *row = fall_rows.ptr() + f * 8;
		SprayFall sf;
		sf.top = Vector3(row[0], row[1], row[2]);
		sf.impact = Vector3(row[3], row[4], row[5]);
		const real_t q = MAX(real_t(row[6]), real_t(0.0));
		sf.h = MAX(real_t(row[7]), real_t(0.0));
		// Reach: 3 (Q H)^0.4 m, at least 4 m (a 20 m fall of 30 l/s wets a few metres; 3.6 m3/s over 330 m about
		// 50 m; the Victoria Falls' 1000 m3/s over 108 m some 300 m, the rainforest's width).
		sf.reach = MAX(real_t(3.0) * TerrainDMath::pow(q * sf.h, real_t(0.4)), real_t(4.0));
		sf.peak = CLAMP(real_t(0.25) + real_t(0.25) * TerrainDMath::log(1.0 + q * sf.h) / TerrainDMath::log(real_t(10.0)), real_t(0.25), real_t(1.0));
		sf.ext = sf.reach * 1.5f;
		sf.x0 = CLAMP(int(Math::floor((MIN(sf.top.x, sf.impact.x) - sf.ext - result_rect.position.x) / spray_cell)), 0, spray_nx - 1);
		sf.x1 = CLAMP(int(Math::ceil((MAX(sf.top.x, sf.impact.x) + sf.ext - result_rect.position.x) / spray_cell)), 0, spray_nx - 1);
		sf.z0 = CLAMP(int(Math::floor((MIN(sf.top.z, sf.impact.z) - sf.ext - result_rect.position.y) / spray_cell)), 0, spray_ny - 1);
		sf.z1 = CLAMP(int(Math::ceil((MAX(sf.top.z, sf.impact.z) + sf.ext - result_rect.position.y) / spray_cell)), 0, spray_ny - 1);
		box_cells += uint64_t(sf.x1 - sf.x0 + 1) * (sf.z1 - sf.z0 + 1);
		spray_falls.push_back(sf);
		// The blocks the fall's reach can touch: a cell within ext of the water's path lies in a block whose centre
		// is within ext plus half the block's diagonal of it.
		const Vector2 a(sf.top.x, sf.top.z), s2 = Vector2(sf.impact.x, sf.impact.z) - a;
		const real_t half_diag = real_t(SPRAY_BLOCK) * 0.5f * spray_cell * real_t(Math::SQRT2) + spray_cell;
		for (int bz = sf.z0 / SPRAY_BLOCK; bz <= sf.z1 / SPRAY_BLOCK; bz++) {
			for (int bx = sf.x0 / SPRAY_BLOCK; bx <= sf.x1 / SPRAY_BLOCK; bx++) {
				int32_t &slot = spray_block_at[bz * spray_bx + bx];
				if (slot >= 0) {
					continue;
				}
				const Vector2 c = result_rect.position + Vector2(bx * SPRAY_BLOCK + (SPRAY_BLOCK - 1) * 0.5f, bz * SPRAY_BLOCK + (SPRAY_BLOCK - 1) * 0.5f) * spray_cell;
				const real_t t = CLAMP((c - a).dot(s2) / MAX(s2.length_squared(), real_t(1e-6)), real_t(0.0), real_t(1.0));
				if ((c - (a + s2 * t)).length() <= sf.ext + half_diag) {
					slot = -2; // touched; given its place below
				}
			}
		}
	}
	int32_t blocks = 0;
	for (int32_t &b : spray_block_at) {
		if (b == -2) {
			b = blocks * SPRAY_BLOCK * SPRAY_BLOCK;
			blocks++;
		}
	}
	spray.resize(uint32_t(blocks) * SPRAY_BLOCK * SPRAY_BLOCK);
	for (float &v : spray) {
		v = 0.0f;
	}
	_splat_spray(0, spray_nx - 1, 0, spray_ny - 1);
	const uint64_t ts2 = OS::get_singleton()->get_ticks_usec();
	if (spray_focus.x > 1e29) {
		spray_focus = result_rect.get_center();
	}
	_spray_window_update(Vector3(spray_focus.x, 0.0, spray_focus.y), true);
	print_verbose(vformat("TerrainGenerator3D: spray from %d falls%s over %d cells of %d in %d blocks of %d: falls %.0f ms, map %.0f ms, texture %.0f ms.", fall_count, falls_cached ? " (world cache)" : "", int64_t(box_cells), int64_t(spray_nx) * spray_ny, blocks, spray_bx * spray_bz, (ts1 - ts0) / 1000.0, (ts2 - ts1) / 1000.0, (OS::get_singleton()->get_ticks_usec() - ts2) / 1000.0));
}

// The spray map's cells x0..x0+nx-1, z0..z0+nz-1 as an L8 image (empty blocks read 0).
Ref<Image> TerrainGenerator3D::_spray_image(int p_x0, int p_z0, int p_nx, int p_nz) const {
	Vector<uint8_t> bytes;
	bytes.resize(p_nx * p_nz);
	uint8_t *w = bytes.ptrw();
	memset(w, 0, bytes.size());
	const int bz_first = p_z0 / SPRAY_BLOCK;
	TerrainClimate::parallel_for((p_z0 + p_nz - 1) / SPRAY_BLOCK - bz_first + 1, [&](int p_row) {
		const int bz = bz_first + p_row;
		for (int bx = p_x0 / SPRAY_BLOCK; bx <= (p_x0 + p_nx - 1) / SPRAY_BLOCK; bx++) {
			const int32_t b = spray_block_at[bz * spray_bx + bx];
			if (b < 0) {
				continue;
			}
			const float *g = spray.ptr() + b;
			const int x0 = MAX(bx * SPRAY_BLOCK, p_x0), x1 = MIN((bx + 1) * SPRAY_BLOCK, p_x0 + p_nx);
			const int z0 = MAX(bz * SPRAY_BLOCK, p_z0), z1 = MIN((bz + 1) * SPRAY_BLOCK, p_z0 + p_nz);
			for (int z = z0; z < z1; z++) {
				const float *row = g + (z - bz * SPRAY_BLOCK) * SPRAY_BLOCK - bx * SPRAY_BLOCK;
				uint8_t *o = w + (z - p_z0) * p_nx - p_x0;
				for (int x = x0; x < x1; x++) {
					o[x] = uint8_t(CLAMP(int(Math::round(row[x] * 255.0f)), 0, 255));
				}
			}
		}
	});
	return Image::create_from_data(p_nx, p_nz, false, Image::FORMAT_L8, bytes);
}

// The spray texture: the whole map when it fits SPRAY_WINDOW² cells (or spray_window is off), else that many cells
// round p_focus, moved when the focus leaves the middle half of it (p_force: built again where it should be now).
void TerrainGenerator3D::_spray_window_update(const Vector3 &p_focus, bool p_force) {
	if (!_spray_ok()) {
		return;
	}
	spray_focus = Vector2(p_focus.x, p_focus.z);
	const bool windowed = spray_window && (spray_nx > SPRAY_WINDOW || spray_ny > SPRAY_WINDOW);
	const int wnx = windowed ? MIN(SPRAY_WINDOW, spray_nx) : spray_nx;
	const int wnz = windowed ? MIN(SPRAY_WINDOW, spray_ny) : spray_ny;
	int wx0 = 0, wz0 = 0;
	if (windowed) {
		const real_t fx = (p_focus.x - result_rect.position.x) / spray_cell, fz = (p_focus.z - result_rect.position.y) / spray_cell;
		if (!p_force && spray_texture.is_valid() && spray_win_nx == wnx && spray_win_nz == wnz && Math::abs(fx - (spray_win_x0 + wnx * 0.5f)) < wnx * 0.25f && Math::abs(fz - (spray_win_z0 + wnz * 0.5f)) < wnz * 0.25f) {
			return;
		}
		// Block aligned, so the copy runs whole block rows.
		wx0 = CLAMP(int(Math::round((fx - wnx * 0.5f) / SPRAY_BLOCK)) * SPRAY_BLOCK, 0, spray_nx - wnx);
		wz0 = CLAMP(int(Math::round((fz - wnz * 0.5f) / SPRAY_BLOCK)) * SPRAY_BLOCK, 0, spray_ny - wnz);
	} else if (!p_force && spray_texture.is_valid() && spray_win_nx == wnx && spray_win_nz == wnz) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const Ref<Image> img = _spray_image(wx0, wz0, wnx, wnz);
	if (spray_texture.is_valid() && spray_texture->get_width() == wnx && spray_texture->get_height() == wnz) {
		spray_texture->update(img);
	} else {
		spray_texture = ImageTexture::create_from_image(img);
	}
	spray_win_x0 = wx0;
	spray_win_z0 = wz0;
	spray_win_nx = wnx;
	spray_win_nz = wnz;
	if (windowed) {
		print_verbose(vformat("TerrainGenerator3D: spray window %d x %d from cell (%d, %d) in %.1f ms.", wnx, wnz, wx0, wz0, (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0));
	}
	if (is_inside_tree()) {
		_publish_globals();
	}
}

bool TerrainGenerator3D::update_spray_focus(const Vector3 &p_focus) {
	_spray_window_update(p_focus);
	if (!_spray_ok() || spray_win_nx < 2) {
		return false;
	}
	const real_t fx = (p_focus.x - result_rect.position.x) / spray_cell, fz = (p_focus.z - result_rect.position.y) / spray_cell;
	return fx >= spray_win_x0 && fx <= spray_win_x0 + spray_win_nx - 1 && fz >= spray_win_z0 && fz <= spray_win_z0 + spray_win_nz - 1;
}

void TerrainGenerator3D::set_spray_window(bool p_enable) {
	if (spray_window == p_enable) {
		return;
	}
	spray_window = p_enable;
	_spray_window_update(Vector3(spray_focus.x, 0.0, spray_focus.y), true);
}

Rect2 TerrainGenerator3D::get_spray_window_rect() const {
	if (spray_win_nx < 2) {
		return Rect2();
	}
	return Rect2(result_rect.position + Vector2(spray_win_x0, spray_win_z0) * spray_cell, Vector2(spray_win_nx - 1, spray_win_nz - 1) * spray_cell);
}

int TerrainGenerator3D::get_spray_blocks() const {
	return SPRAY_BLOCK > 0 ? int(spray.size() / (SPRAY_BLOCK * SPRAY_BLOCK)) : 0;
}

// Adds the falls' spray over the cells x0..x1, z0..z1 (cleared first by the caller). Bands of rows in parallel;
// within a band the falls go in order, so a cell's falls combine as they did serially.
void TerrainGenerator3D::_splat_spray(int p_x0, int p_x1, int p_z0, int p_z1) {
	const int BAND = 32;
	const LocalVector<SprayFall> &fs = spray_falls;
	const int rows = p_z1 - p_z0 + 1;
	TerrainClimate::parallel_for((rows + BAND - 1) / BAND, [&](int p_band) {
		const int bz0 = p_z0 + p_band * BAND, bz1 = MIN(bz0 + BAND - 1, p_z1);
		for (const SprayFall &sf : fs) {
			if (sf.z1 < bz0 || sf.z0 > bz1 || sf.x1 < p_x0 || sf.x0 > p_x1) {
				continue;
			}
			const Vector3 &top = sf.top;
			const Vector3 seg = sf.impact - top;
			for (int z = MAX(sf.z0, bz0); z <= MIN(sf.z1, bz1); z++) {
				for (int x = MAX(sf.x0, p_x0); x <= MIN(sf.x1, p_x1); x++) {
					const real_t px = result_rect.position.x + x * spray_cell;
					const real_t pz = result_rect.position.y + z * spray_cell;
					// Horizontal distance to the water's path in plan (lip to impact); the curtain wets everything
					// below the lip beside it, more the further down (the sheet breaks into spray as it falls), most
					// at the impact.
					const Vector2 s2(seg.x, seg.z);
					const real_t t = CLAMP(Vector2(px - top.x, pz - top.z).dot(s2) / MAX(s2.length_squared(), real_t(1e-6)), real_t(0.0), real_t(1.0));
					const Vector2 c(top.x + s2.x * t, top.z + s2.y * t);
					const real_t d = Vector2(px - c.x, pz - c.y).length();
					if (d > sf.ext) {
						continue; // before the ground is read: most of a long fall's box is outside its reach
					}
					float *blk = _spray_block(x, z);
					if (!blk) {
						continue; // cannot happen: the blocks within reach were given their cells
					}
					const Vector3 p(px, _ground(px, pz), pz);
					const real_t above = MAX(p.y - MAX(top.y, sf.impact.y), real_t(0.0));
					const real_t down = CLAMP((top.y - p.y) / MAX(sf.h, real_t(1.0)), real_t(0.0), real_t(1.0));
					const real_t source = 0.35f + 0.65f * down * down;
					const real_t v = sf.peak * source * TerrainDMath::exp(-2.0f * d / sf.reach) * TerrainDMath::exp(-above / (0.25f * sf.reach + 2.0f));
					float &o = blk[(z % SPRAY_BLOCK) * SPRAY_BLOCK + x % SPRAY_BLOCK];
					o = 1.0f - (1.0f - o) * (1.0f - float(MIN(v, real_t(1.0)))); // several falls add like probabilities
				}
			}
		}
	});
}

/* Sky occlusion (docs/ideas/terrain-material.md, "Sky occlusion") */

// The final ground on a grid sky_cell apart, its sky view factor and bent normal (TerrainSky), as an RGBA8 texture:
// r the sky view factor, gba the bent normal * 0.5 + 0.5.
void TerrainGenerator3D::_bake_sky() {
	// The window's tiles read the ground and the whole-world grid: let any under way finish, then start again.
	if (sky_near_group >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(sky_near_group);
		sky_near_group = -1;
	}
	memdelete_notnull(sky_near_job);
	sky_near_job = nullptr;
	_sun_near_reset(); // its lines read the whole-world grid
	for (SkyNearSlot &sl : sky_slots) {
		sl = SkyNearSlot();
	}
	sky_near = false;
	sky_near_lo = sky_near_want = Vector2i(INT_MIN, INT_MIN);
	sky_near_texture.unref();
	for (Vector<uint8_t> &l : sky_near_layers) {
		l.clear();
	}
	sky_near_cache_base = String();
	sky_grid_cell = sky_cell;
	sky_vis.clear();
	sky_horizon.clear();
	sky_sh.clear();
	sun_heights.clear();
	sun_azimuth_done = -1000.0;
	ground_albedo_texture.unref();
	ground_albedo.clear();
	ground_albedo_version = 0;
	ground_albedo_wait = 0.0;
	sky_nx = sky_ny = 0;
	if (!sky_occlusion || nx < 2 || ny < 2 || !nest_parent.is_empty()) {
		// (A nest's sky and sun are its parent's maps, baked over the nest's ground through the parent's.)
		sky_texture.unref();
		last_sky_msec = 0.0;
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// A large world: the whole-world grid at sky_far_cell, fine nodes only in the window round the camera.
	const int64_t fine_n = int64_t(Math::floor((nx - 1) * result_cell / sky_cell) + 1) * int64_t(Math::floor((ny - 1) * result_cell / sky_cell) + 1);
	sky_near = fine_n > SKY_FULL_NODES && sky_far_cell > sky_cell;
	sky_grid_cell = sky_near ? sky_far_cell : sky_cell;
	if (sky_near && WorldCache::is_enabled()) {
		WorldCacheKey key("sky_tile_base");
		if (key.object(this)) {
			hash_result([&](const void *p_data, size_t p_size) { key.bytes(p_data, p_size); });
			const double place[] = { double(sky_cell), double(sky_grid_cell), double(sky_distance), double(SKY_TILE), double(SKY_APRON) };
			key.bytes(place, sizeof(place));
			sky_near_cache_base = key.finish();
		}
	}
	sky_nx = MAX(2, int(Math::floor((nx - 1) * result_cell / sky_grid_cell)) + 1);
	sky_ny = MAX(2, int(Math::floor((ny - 1) * result_cell / sky_grid_cell)) + 1);
	const int n = sky_nx * sky_ny;
	LocalVector<float> h;
	h.resize(n);
	_fill(result_rect.position.x, result_rect.position.y, sky_grid_cell, sky_nx, sky_ny, h.ptr());
	for (int i = 0; i < n; i++) {
		if (Math::is_nan(h[i])) {
			h[i] = result_min;
		}
	}
	sun_heights.resize(n);
	memcpy(sun_heights.ptr(), h.ptr(), n * sizeof(float));
	sun_azimuth_done = -1000.0; // the ground changed: redo the sun's horizons
	sky_vis.resize(n);
	sky_horizon.resize(size_t(n) * TerrainSky::DIRECTIONS);
	TerrainSky::compute(h.ptr(), sky_nx, sky_ny, float(sky_grid_cell), float(sky_distance), sky_vis.ptr(), sky_horizon.ptr());
	// Until the sky's own light is read (update_sky_light), an even sky.
	TerrainSky::SkyBins even;
	TerrainSky::even_sky(even);
	_sky_light(&even);
	sky_light_last.clear();
	sky_light_wait = 0.0;
	if (is_inside_tree()) {
		set_process_internal(true); // the sky window, and the ground's albedo once a material gives it
	}
	last_sky_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
}

void TerrainGenerator3D::_ground_albedo_node(void *p_self, uint32_t p_index) {
	TerrainGenerator3D *g = static_cast<TerrainGenerator3D *>(p_self);
	const int i = g->ground_albedo_done + int(p_index);
	const Vector2 step = Vector2(g->sky_nx - 1, g->sky_ny - 1) * g->sky_grid_cell / Vector2(g->ground_albedo_size - Vector2i(1, 1));
	const Vector3 at(g->result_rect.position.x + (i % g->ground_albedo_size.x) * step.x, 0, g->result_rect.position.y + (i / g->ground_albedo_size.x) * step.y);
	Color &out = g->ground_albedo[i];
	out = Color(0, 0, 0);
	const LocalVector<WorldGroundColorProvider *> *list = WorldContracts::ground_color_providers_list();
	for (const WorldGroundColorProvider *p : *list) {
		const Color c = p->contract_ground_albedo_at(at);
		if (c.a >= 0.0f) {
			out = Color(MAX(c.r, 1e-4f), MAX(c.g, 1e-4f), MAX(c.b, 1e-4f)); // zero: not known
			break;
		}
	}
}

// A slice of the ground's albedo a frame on the worker threads, waited for: the ground and its colours are edited on
// this thread, so nothing changes under it. Colours that keep changing are taken up again every two seconds.
void TerrainGenerator3D::_ground_albedo_poll(double p_delta) {
	const LocalVector<WorldGroundColorProvider *> *list = WorldContracts::ground_color_providers_list();
	if (sky_nx < 2 || !list || list->is_empty()) {
		return;
	}
	if (ground_albedo.is_empty()) {
		ground_albedo_wait -= p_delta;
		if (ground_albedo_version == WorldContracts::get_ground_color_version() || ground_albedo_wait > 0.0) {
			return;
		}
		ground_albedo_version = WorldContracts::get_ground_color_version();
		// The sky grid's own nodes up to GROUND_ALBEDO_SIDE a side; the shader reads it by its share of the same rectangle.
		ground_albedo_size = Vector2i(MIN(sky_nx, GROUND_ALBEDO_SIDE), MIN(sky_ny, GROUND_ALBEDO_SIDE));
		ground_albedo.resize(ground_albedo_size.x * ground_albedo_size.y);
		ground_albedo_done = 0;
	}
	const int count = MIN(ground_albedo_texture.is_null() ? GROUND_ALBEDO_FIRST : GROUND_ALBEDO_SLICE, int(ground_albedo.size()) - ground_albedo_done);
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_ground_albedo_node, this, count, -1, true, SNAME("TerrainGroundAlbedo"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	ground_albedo_done += count;
	if (ground_albedo_done < int(ground_albedo.size())) {
		return;
	}
	Vector<uint8_t> bytes;
	bytes.resize(ground_albedo.size() * 4 * sizeof(uint16_t));
	uint16_t *w = reinterpret_cast<uint16_t *>(bytes.ptrw());
	for (uint32_t i = 0; i < ground_albedo.size(); i++) {
		for (int k = 0; k < 4; k++) {
			w[i * 4 + k] = Math::make_half_float(ground_albedo[i][k]);
		}
	}
	const Ref<Image> img = Image::create_from_data(ground_albedo_size.x, ground_albedo_size.y, false, Image::FORMAT_RGBAH, bytes);
	ground_albedo.clear();
	ground_albedo_wait = 2.0;
	if (ground_albedo_texture.is_valid()) {
		ground_albedo_texture->update(img);
	} else {
		ground_albedo_texture = ImageTexture::create_from_image(img);
		if (is_inside_tree()) {
			_publish_globals();
		}
	}
}

void TerrainGenerator3D::_upload_sky() {
	Vector<Ref<Image>> layers;
	for (int l = 0; l < 3; l++) {
		const Ref<Image> img = get_sky_image(l);
		if (img.is_null()) {
			return;
		}
		layers.push_back(img);
	}
	if (sky_texture.is_valid() && sky_texture->get_width() == sky_nx && sky_texture->get_height() == sky_ny) {
		for (int l = 0; l < 3; l++) {
			sky_texture->update_layer(layers[l], l);
		}
	} else {
		sky_texture.instantiate();
		sky_texture->create_from_images(layers);
	}
}

namespace {
struct SkyLightJob {
	const TerrainSky::SkyBins *bins;
	const uint8_t *horizon;
	float *sh;
	float inv_c0;
	int nx;
};
constexpr int SKY_SH = TerrainSky::SH;
} // namespace

void TerrainGenerator3D::_sky_light_row(void *p_job, uint32_t p_row) {
	const SkyLightJob *job = static_cast<const SkyLightJob *>(p_job);
	for (int x = 0; x < job->nx; x++) {
		const size_t i = size_t(p_row) * job->nx + x;
		float *sh = job->sh + i * SKY_SH;
		TerrainSky::seen_sky(*job->bins, job->horizon + i * TerrainSky::DIRECTIONS, sh);
		for (int k = 0; k < SKY_SH; k++) {
			sh[k] *= job->inv_c0;
		}
	}
}

// Every node's seen sky from these bins, and the texture.
void TerrainGenerator3D::_sky_light(const void *p_bins) {
	const TerrainSky::SkyBins &bins = *static_cast<const TerrainSky::SkyBins *>(p_bins);
	const int n = sky_nx * sky_ny;
	if (sky_nx < 2 || sky_horizon.size() != size_t(n) * TerrainSky::DIRECTIONS || !(bins.full[0] > 0.0f)) {
		return;
	}
	const float inv = 1.0f / bins.full[0];
	for (int k = 0; k < SKY_SH; k++) {
		sky_full[k] = bins.full[k] * inv;
	}
	sky_below = TerrainSky::mean_below(bins) * inv;
	sky_sh.resize(n * SKY_SH);
	SkyLightJob job{ &bins, sky_horizon.ptr(), sky_sh.ptr(), inv, sky_nx };
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sky_light_row, &job, sky_ny, -1, true, SNAME("TerrainSkyLight"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	_upload_sky();
	// The window's tiles with the same light.
	sky_bins = bins;
	sky_bins_set = true;
	if (sky_near && sky_near_lo.x != INT_MIN) {
		for (int i = 0; i < SKY_WINDOW * SKY_WINDOW; i++) {
			_sky_near_shade(i);
		}
		_sky_near_upload();
	}
	if (is_inside_tree()) {
		_publish_globals();
	}
}

// The ground's occlusion of the sky as it is now: from a radiance panorama of the sky (as
// RenderingServer.sky_bake_panorama returns it), the share of the light raster gathers around each node's bent
// normal that really reaches it past its horizons. A low sunset glow behind a ridge is then taken away, where an
// even sky's view factor would leave most of it.
bool TerrainGenerator3D::update_sky_light(const Ref<Image> &p_panorama) {
	ERR_FAIL_COND_V(p_panorama.is_null() || p_panorama->is_empty(), false);
	const int n = sky_nx * sky_ny;
	if (sky_nx < 2 || sky_horizon.size() != size_t(n) * TerrainSky::DIRECTIONS) {
		return false;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Ref<Image> pano = p_panorama;
	if (pano->get_format() != Image::FORMAT_RGBF) {
		pano = p_panorama->duplicate();
		pano->convert(Image::FORMAT_RGBF);
	}
	const Vector<uint8_t> data = pano->get_data();
	TerrainSky::SkyBins bins;
	TerrainSky::gather_sky(reinterpret_cast<const float *>(data.ptr()), pano->get_width(), pano->get_height(), bins);
	_sky_light(&bins);
	last_sky_light_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	return true;
}

void TerrainGenerator3D::set_sky_light_source(const NodePath &p_path) {
	sky_light_source = p_path;
	sky_light_wait = 0.0;
	sky_light_last.clear();
	if (is_inside_tree()) {
		set_process_internal(!sky_light_source.is_empty() || sun_shadows || sky_near || (sky_occlusion && sky_nx >= 2));
	}
}

void TerrainGenerator3D::_sky_light_poll(double p_delta) {
	sky_light_wait -= p_delta;
	if (sky_light_wait > 0.0 || sky_nx < 2) {
		return;
	}
	Node *src = get_node_or_null(sky_light_source);
	if (!src) {
		return;
	}
	Ref<Environment> env;
	if (WorldEnvironment *we = Object::cast_to<WorldEnvironment>(src)) {
		env = we->get_environment();
	} else if (Camera3D *cam = Object::cast_to<Camera3D>(src)) {
		env = cam->get_environment();
	}
	if (env.is_null() || env->get_sky().is_null()) {
		return;
	}
	if (sky_light_pending) {
		return;
	}
	// A small panorama is enough for light this broad (the bins are 22.5 by 11.25 degrees). Read back without
	// stalling the GPU: the panorama arrives a few frames later (_sky_light_ready()).
	sky_light_pending = true;
	RenderingServer::get_singleton()->sky_bake_panorama_async(env->get_sky()->get_rid(), 1.0, false, Size2i(64, 32), callable_mp(this, &TerrainGenerator3D::_sky_light_ready));
}

void TerrainGenerator3D::_sky_light_ready(const Ref<Image> &p_pano) {
	sky_light_pending = false;
	if (sky_nx < 2 || sky_light_source.is_empty()) {
		return;
	}
	Ref<Image> pano = p_pano;
	if (pano.is_null() || pano->is_empty()) {
		return;
	}
	pano->convert(Image::FORMAT_RGBF);
	const Vector<uint8_t> data = pano->get_data();
	const float *f = reinterpret_cast<const float *>(data.ptr());
	const int count = data.size() / int(sizeof(float));
	double sum = 0.0;
	for (int i = 0; i < count; i++) {
		sum += f[i];
	}
	if (!(sum > 1e-6)) {
		return; // the sky is not drawn yet: try again next frame
	}
	sky_light_wait = sky_light_interval;
	// Skip the update while the sky stays within 2% of the last one used.
	if (sky_light_last.size() == count) {
		double diff = 0.0, total = 0.0;
		const float *l = sky_light_last.ptr();
		for (int i = 0; i < count; i++) {
			diff += Math::abs(f[i] - l[i]);
			total += Math::abs(l[i]);
		}
		if (diff <= 0.02 * MAX(total, 1e-9)) {
			return;
		}
	}
	sky_light_last.resize(count);
	memcpy(sky_light_last.ptrw(), f, count * sizeof(float));
	update_sky_light(pano);
}

/* The fine sky window on a large world (docs/ideas/steep-ranges.md, "Sky occlusion near the camera") */

TerrainGenerator3D::~TerrainGenerator3D() {
	_nest_detach_all();
	if (TerrainGenerator3D *p = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(nest_parent_id))) {
		p->_nest_remove(this);
	}
	_sun_near_finish(true);
	if (sky_near_group >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(sky_near_group);
	}
	memdelete_notnull(sky_near_job);
}

Rect2 TerrainGenerator3D::_sky_near_rect() const {
	if (!sky_near || sky_near_lo.x == INT_MIN) {
		return Rect2();
	}
	const real_t t = SKY_TILE * sky_cell;
	return Rect2(result_rect.position + Vector2(sky_near_lo) * t, Vector2(1, 1) * ((SKY_WINDOW * SKY_TILE - 1) * sky_cell));
}

// One tile: fine heights over it and SKY_APRON nodes round it, the whole-world grid past that; horizons and view
// factor from the world cache when it holds them.
void TerrainGenerator3D::_sky_near_tile(void *p_job, uint32_t p_index) {
	SkyNearJob *job = static_cast<SkyNearJob *>(p_job);
	const TerrainGenerator3D *g = job->gen;
	const Vector2i t = job->tiles[p_index];
	SkyNearSlot &out = job->out[p_index];
	out.tile = t;
	const int w = SKY_TILE;
	out.horizon.resize(w * w * TerrainSky::DIRECTIONS);
	out.vis.resize(w * w);
	String name;
	if (!job->cache_base.is_empty()) {
		WorldCacheKey key("sky_tile");
		const CharString base = job->cache_base.ascii();
		key.bytes(base.get_data(), base.length());
		key.value(int32_t(t.x));
		key.value(int32_t(t.y));
		name = key.finish();
		Vector<uint8_t> data;
		const size_t hb = out.horizon.size(), vb = out.vis.size() * sizeof(float);
		if (WorldCache::load_any("sky_tile", name, data) && size_t(data.size()) == hb + vb) {
			memcpy(out.horizon.ptr(), data.ptr(), hb);
			memcpy(out.vis.ptr(), data.ptr() + hb, vb);
			return;
		}
	}
	const int fw = w + 2 * SKY_APRON;
	const int nx0 = t.x * w - SKY_APRON, nz0 = t.y * w - SKY_APRON; // the fine grid's first node
	LocalVector<float> h;
	h.resize(fw * fw);
	for (int z = 0; z < fw; z++) {
		const real_t wz = g->result_rect.position.y + (nz0 + z) * g->sky_cell;
		for (int x = 0; x < fw; x++) {
			const float v = g->_ground(g->result_rect.position.x + (nx0 + x) * g->sky_cell, wz);
			h[z * fw + x] = Math::is_nan(v) ? float(g->result_min) : v;
		}
	}
	TerrainSky::TileJob tj;
	tj.h = h.ptr();
	tj.nx = tj.ny = fw;
	tj.cell = float(g->sky_cell);
	tj.x0 = tj.z0 = SKY_APRON;
	tj.w = w;
	tj.fh = g->sun_heights.ptr();
	tj.fnx = g->sky_nx;
	tj.fny = g->sky_ny;
	tj.fcell = float(g->sky_grid_cell);
	tj.ox = float(nx0 * g->sky_cell / g->sky_grid_cell);
	tj.oz = float(nz0 * g->sky_cell / g->sky_grid_cell);
	tj.max_r = float(g->sky_distance / g->sky_cell);
	tj.vis = out.vis.ptr();
	tj.horizon = out.horizon.ptr();
	TerrainSky::set_directions(tj.dx, tj.dz);
	tj.run();
	if (!name.is_empty()) {
		Vector<uint8_t> data;
		const size_t hb = out.horizon.size(), vb = out.vis.size() * sizeof(float);
		data.resize(hb + vb);
		memcpy(data.ptrw(), out.horizon.ptr(), hb);
		memcpy(data.ptrw() + hb, out.vis.ptr(), vb);
		WorldCache::store("sky_tile", name, data.ptr(), data.size());
	}
}

// Starts the tiles the window asked for lacks (one batch at a time; the window drawn changes when it completes).
void TerrainGenerator3D::_sky_near_launch() {
	if (!sky_near || sky_near_group >= 0 || sky_near_want.x == INT_MIN || sky_near_want == sky_near_lo || sun_heights.size() != uint32_t(sky_nx * sky_ny)) {
		return;
	}
	SkyNearJob *job = memnew(SkyNearJob);
	job->gen = this;
	job->cache_base = sky_near_cache_base;
	job->lo = sky_near_want;
	for (int z = 0; z < SKY_WINDOW; z++) {
		for (int x = 0; x < SKY_WINDOW; x++) {
			const Vector2i t = sky_near_want + Vector2i(x, z);
			const int slot = Math::posmod(t.y, SKY_WINDOW) * SKY_WINDOW + Math::posmod(t.x, SKY_WINDOW);
			if (sky_slots[slot].tile != t) {
				job->tiles.push_back(t);
			}
		}
	}
	if (job->tiles.is_empty()) {
		memdelete(job);
		sky_near_lo = sky_near_want;
		_sky_near_upload();
		return;
	}
	job->out.resize(job->tiles.size());
	sky_near_job = job;
	sky_near_group = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sky_near_tile, job, int(job->tiles.size()), -1, true, SNAME("TerrainSkyNear"));
}

// Takes a finished batch into the window: the tiles into their slots, shaded with the sky light, uploaded, and the
// window drawn moves to it.
void TerrainGenerator3D::_sky_near_finish(bool p_wait) {
	if (sky_near_group < 0) {
		return;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	if (!p_wait && !pool->is_group_task_completed(sky_near_group)) {
		return;
	}
	pool->wait_for_group_task_completion(sky_near_group);
	sky_near_group = -1;
	SkyNearJob *job = sky_near_job;
	sky_near_job = nullptr;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	for (uint32_t i = 0; i < job->tiles.size(); i++) {
		const Vector2i t = job->tiles[i];
		const int slot = Math::posmod(t.y, SKY_WINDOW) * SKY_WINDOW + Math::posmod(t.x, SKY_WINDOW);
		sky_slots[slot] = std::move(job->out[i]);
		_sky_near_shade(slot);
	}
	sky_near_lo = job->lo;
	print_verbose(vformat("TerrainGenerator3D: sky window at tile %s, %d tiles (shaded in %.0f ms).", sky_near_lo, int(job->tiles.size()), (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0));
	memdelete(job);
	_sky_near_upload();
	_sky_near_launch(); // the camera may have moved on meanwhile
}

// A slot's seen sky (nine harmonics a node) into the texture's layers.
void TerrainGenerator3D::_sky_near_shade(int p_slot) {
	const SkyNearSlot &sl = sky_slots[p_slot];
	const int side = SKY_WINDOW * SKY_TILE;
	const size_t layer_bytes = size_t(side) * side * 4 * sizeof(uint16_t);
	for (Vector<uint8_t> &l : sky_near_layers) {
		if (size_t(l.size()) != layer_bytes) {
			l.resize(layer_bytes);
			memset(l.ptrw(), 0, layer_bytes);
		}
	}
	if (sl.tile.x == INT_MIN || sl.horizon.size() != uint32_t(SKY_TILE * SKY_TILE * TerrainSky::DIRECTIONS)) {
		return;
	}
	TerrainSky::SkyBins even;
	const TerrainSky::SkyBins *bins = &sky_bins;
	if (!sky_bins_set) {
		TerrainSky::even_sky(even);
		bins = &even;
	}
	const float inv = bins->full[0] > 0.0f ? 1.0f / bins->full[0] : 0.0f;
	const int sx = (p_slot % SKY_WINDOW) * SKY_TILE, sz = (p_slot / SKY_WINDOW) * SKY_TILE;
	uint16_t *lay[3] = { reinterpret_cast<uint16_t *>(sky_near_layers[0].ptrw()), reinterpret_cast<uint16_t *>(sky_near_layers[1].ptrw()), reinterpret_cast<uint16_t *>(sky_near_layers[2].ptrw()) };
	float sh[SKY_SH];
	for (int z = 0; z < SKY_TILE; z++) {
		for (int x = 0; x < SKY_TILE; x++) {
			TerrainSky::seen_sky(*bins, sl.horizon.ptr() + size_t(z * SKY_TILE + x) * TerrainSky::DIRECTIONS, sh);
			const size_t texel = (size_t(sz + z) * side + sx + x) * 4;
			for (int c = 0; c < SKY_SH; c++) {
				lay[c / 4][texel + c % 4] = Math::make_half_float(sh[c] * inv);
			}
		}
	}
}

void TerrainGenerator3D::_sky_near_upload() {
	const int side = SKY_WINDOW * SKY_TILE;
	if (sky_near_layers[0].size() != side * side * 4 * int(sizeof(uint16_t))) {
		return;
	}
	Vector<Ref<Image>> layers;
	for (int l = 0; l < 3; l++) {
		layers.push_back(Image::create_from_data(side, side, false, Image::FORMAT_RGBAH, sky_near_layers[l]));
	}
	if (sky_near_texture.is_valid() && sky_near_texture->get_width() == side) {
		for (int l = 0; l < 3; l++) {
			sky_near_texture->update_layer(layers[l], l);
		}
	} else {
		sky_near_texture.instantiate();
		sky_near_texture->create_from_images(layers);
	}
	if (is_inside_tree()) {
		_publish_globals();
	}
}

bool TerrainGenerator3D::update_sky_focus(const Vector3 &p_focus, bool p_wait) {
	if (!sky_near) {
		return false;
	}
	const real_t t = SKY_TILE * sky_cell;
	const int tiles_x = int(Math::ceil((nx - 1) * result_cell / t)), tiles_z = int(Math::ceil((ny - 1) * result_cell / t));
	const Vector2i c(int(Math::floor((p_focus.x - result_rect.position.x) / t)), int(Math::floor((p_focus.z - result_rect.position.y) / t)));
	sky_near_want = Vector2i(CLAMP(c.x - SKY_WINDOW / 2, 0, MAX(tiles_x - SKY_WINDOW, 0)), CLAMP(c.y - SKY_WINDOW / 2, 0, MAX(tiles_z - SKY_WINDOW, 0)));
	_sky_near_finish(false);
	_sky_near_launch();
	while (p_wait && (sky_near_group >= 0 || sky_near_lo != sky_near_want)) {
		if (sky_near_group < 0) {
			_sky_near_launch();
			if (sky_near_group < 0) {
				break;
			}
		}
		_sky_near_finish(true);
	}
	return true;
}

/* Far sun shadows (docs/ideas/terrain-material.md, "Far sun shadows") */

namespace {
struct SunHorizonJob {
	const float *h;
	int nx, nz, ns, nt;
	float cell, ox, oz, dx, dz, s0, t0;
	float *out; // nt rows of ns samples of (slope, 1 / run, height)
};
} // namespace

void TerrainGenerator3D::_sun_horizon_lines(void *p_job, uint32_t p_part) {
	const SunHorizonJob *job = static_cast<const SunHorizonJob *>(p_job);
	LocalVector<float> hs, hh;
	hs.resize(job->ns);
	hh.resize(job->ns);
	const int per = 16;
	for (int line = int(p_part) * per; line < MIN(int(p_part + 1) * per, job->nt); line++) {
		TerrainSky::sun_horizon_line(job->h, job->nx, job->nz, job->cell, job->ox, job->oz, job->dx, job->dz, job->s0, job->t0, job->ns, line, job->out + size_t(line) * job->ns * 3, hs.ptr(), hh.ptr());
	}
}

// The ground's horizon toward the sun (p_to_sun, world, toward the light) for the terrain material's far shadows,
// on the sky grid's heights turned to the sun's azimuth. Skipped while the azimuth stays within a quarter degree of
// the last built (the map does not depend on the sun's elevation). Returns true when it was rebuilt.
bool TerrainGenerator3D::update_sun_horizon(const Vector3 &p_to_sun) {
	const int n = sky_nx * sky_ny;
	if (!sun_shadows || sky_nx < 2 || sun_heights.size() != uint32_t(n)) {
		return false;
	}
	const Vector2 d2(p_to_sun.x, p_to_sun.z);
	if (d2.length() < 1e-4) {
		return false; // the sun overhead: no shadows to cast
	}
	const real_t az = TerrainDMath::atan2(d2.y, d2.x);
	if (Math::abs(Math::angle_difference(az, sun_azimuth_done)) < Math::deg_to_rad(real_t(0.25))) {
		return false;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const Vector2 d = d2.normalized();
	const Vector2 u(-d.y, d.x);
	const real_t c = sky_grid_cell;
	const Vector2 o = result_rect.position;
	const Vector2 span((sky_nx - 1) * c, (sky_ny - 1) * c);
	real_t s_lo = 1e30, s_hi = -1e30, t_lo = 1e30, t_hi = -1e30;
	for (int k = 0; k < 4; k++) {
		const Vector2 q = o + Vector2(k & 1 ? span.x : 0.0, k & 2 ? span.y : 0.0);
		s_lo = MIN(s_lo, q.dot(d));
		s_hi = MAX(s_hi, q.dot(d));
		t_lo = MIN(t_lo, q.dot(u));
		t_hi = MAX(t_hi, q.dot(u));
	}
	const int ns = int(Math::ceil((s_hi - s_lo) / c)) + 1;
	const int nt = int(Math::ceil((t_hi - t_lo) / c)) + 1;
	Vector<float> data;
	data.resize(ns * nt * 3);
	SunHorizonJob job{ sun_heights.ptr(), sky_nx, sky_ny, ns, nt, float(c), float(o.x), float(o.y), float(d.x), float(d.y), float(s_lo), float(t_lo), data.ptrw() };
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sun_horizon_lines, &job, (nt + 15) / 16, -1, true, SNAME("TerrainSunHorizon"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	Vector<uint8_t> bytes;
	bytes.resize(data.size() * int(sizeof(float)));
	memcpy(bytes.ptrw(), data.ptr(), bytes.size());
	Ref<Image> img = Image::create_from_data(ns, nt, false, Image::FORMAT_RGBF, bytes);
	if (sun_horizon_texture.is_valid() && sun_horizon_texture->get_width() == ns && sun_horizon_texture->get_height() == nt) {
		sun_horizon_texture->update(img);
	} else {
		sun_horizon_texture = ImageTexture::create_from_image(img);
	}
	sun_horizon_frame = Vector4(d.x, d.y, s_lo, t_lo);
	sun_horizon_size = Vector4((ns - 1) * c, (nt - 1) * c, 1.0, 0.0);
	sun_azimuth_done = az;
	sun_dir_done = d;
	last_sun_horizon_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	_publish_globals();
	return true;
}

/* Far sun shadows near the camera (docs/ideas/steep-ranges.md, "Far sun shadows near the camera") */

void TerrainGenerator3D::_sun_near_reset() {
	_sun_near_finish(true);
	sun_near_texture.unref();
	sun_near_size = Vector4();
	sun_near_centre = Vector2(1e30, 1e30);
	sun_near_azimuth = -1000.0;
}

// One fine line: the whole-world grid from the world's sun side to the window's, then the fine heights across it.
void TerrainGenerator3D::_sun_near_lines(void *p_job, uint32_t p_part) {
	SunNearJob *job = static_cast<SunNearJob *>(p_job);
	const TerrainGenerator3D *g = job->gen;
	const float c = float(g->sky_grid_cell), fc = float(g->sky_cell);
	const float ox = float(g->result_rect.position.x), oz = float(g->result_rect.position.y);
	const int cnx = g->sky_nx, cnz = g->sky_ny;
	const float *ch = g->sun_heights.ptr();
	const float dx = job->d.x, dz = job->d.y, ux = -dz, uz = dx;
	const float s0 = job->frame.z, t0 = job->frame.w;
	const float s_win_hi = s0 + (job->ns - 1) * fc;
	LocalVector<float> hs, hh;
	hs.resize(job->ns + int(Math::ceil((job->world_s_hi - s_win_hi) / c)) + 4);
	hh.resize(hs.size());
	const int per = 16;
	for (int line = int(p_part) * per; line < MIN(int(p_part + 1) * per, job->nt); line++) {
		const float t = t0 + line * fc;
		float *out = job->out.ptrw() + size_t(line) * job->ns * 3;
		int top = 0;
		auto push = [&](float sv, float hv) {
			while (top >= 2 && (hh[top - 2] - hv) * (hs[top - 1] - sv) >= (hh[top - 1] - hv) * (hs[top - 2] - sv)) {
				top--;
			}
			hs[top] = sv;
			hh[top] = hv;
			top++;
		};
		// The coarse part: the world's ground toward the sun, past the window.
		for (float sv = float(job->world_s_hi); sv > s_win_hi; sv -= c) {
			const float gx = (sv * dx + t * ux - ox) / c, gz = (sv * dz + t * uz - oz) / c;
			if (gx < 0.0f || gz < 0.0f || gx > float(cnx - 1) || gz > float(cnz - 1)) {
				continue;
			}
			const int x0 = MIN(int(gx), cnx - 2), z0 = MIN(int(gz), cnz - 2);
			const float fx = gx - x0, fz = gz - z0;
			const float *r0 = ch + z0 * cnx + x0;
			push(sv, (r0[0] * (1.0f - fx) + r0[1] * fx) * (1.0f - fz) + (r0[cnx] * (1.0f - fx) + r0[cnx + 1] * fx) * fz);
		}
		// The window on its fine heights.
		for (int k = job->ns - 1; k >= 0; k--) {
			const float sv = s0 + k * fc;
			const float gx = (sv * dx + t * ux - job->fine_o.x) / fc, gz = (sv * dz + t * uz - job->fine_o.y) / fc;
			if (gx < 0.0f || gz < 0.0f || gx > float(job->fine_w - 1) || gz > float(job->fine_h - 1)) {
				out[3 * k] = -1.0f;
				out[3 * k + 1] = 0.0f;
				out[3 * k + 2] = 0.0f;
				continue;
			}
			const int x0 = MIN(int(gx), job->fine_w - 2), z0 = MIN(int(gz), job->fine_h - 2);
			const float fx = gx - x0, fz = gz - z0;
			const float *r0 = job->fine.ptr() + z0 * job->fine_w + x0;
			const float hv = (r0[0] * (1.0f - fx) + r0[1] * fx) * (1.0f - fz) + (r0[job->fine_w] * (1.0f - fx) + r0[job->fine_w + 1] * fx) * fz;
			while (top >= 2 && (hh[top - 2] - hv) * (hs[top - 1] - sv) >= (hh[top - 1] - hv) * (hs[top - 2] - sv)) {
				top--;
			}
			out[3 * k] = top > 0 ? (hh[top - 1] - hv) / (hs[top - 1] - sv) : -1.0f;
			out[3 * k + 1] = top > 0 ? 1.0f / (hs[top - 1] - sv) : 0.0f;
			out[3 * k + 2] = hv;
			hs[top] = sv;
			hh[top] = hv;
			top++;
		}
	}
}

void TerrainGenerator3D::_sun_near_run(void *p_job) {
	SunNearJob *job = static_cast<SunNearJob *>(p_job);
	const TerrainGenerator3D *g = job->gen;
	const uint64_t t_start = OS::get_singleton()->get_ticks_usec();
	const real_t fc = g->sky_cell;
	const Vector2 d = job->d, u(-d.y, d.x);
	// The window's corners in the world, and the fine heights over their box (nodes on the world's sky_cell grid).
	const real_t half = SUN_WINDOW * 0.5;
	const real_t sc = job->centre.dot(d), tc = job->centre.dot(u);
	const real_t s0 = Math::floor((sc - half) / fc) * fc, t0 = Math::floor((tc - half) / fc) * fc;
	job->ns = int(SUN_WINDOW / fc) + 1;
	job->nt = job->ns;
	Vector2 lo(1e30, 1e30), hi(-1e30, -1e30);
	for (int k = 0; k < 4; k++) {
		const real_t sv = s0 + (k & 1 ? (job->ns - 1) * fc : 0.0), tv = t0 + (k & 2 ? (job->nt - 1) * fc : 0.0);
		const Vector2 w = d * sv + u * tv;
		lo = lo.min(w);
		hi = hi.max(w);
	}
	const Vector2 ro = g->result_rect.position, rend = g->result_rect.get_end();
	lo = lo.max(ro);
	hi = hi.min(rend);
	job->fine_o = ro + ((lo - ro) / fc).floor() * fc;
	job->fine_w = MAX(int(Math::ceil((hi.x - job->fine_o.x) / fc)) + 2, 2);
	job->fine_h = MAX(int(Math::ceil((hi.y - job->fine_o.y) / fc)) + 2, 2);
	job->fine.resize(job->fine_w * job->fine_h);
	g->_fill(job->fine_o.x, job->fine_o.y, fc, job->fine_w, job->fine_h, job->fine.ptr());
	for (float &v : job->fine) {
		if (Math::is_nan(v)) {
			v = float(g->result_min);
		}
	}
	job->frame = Vector4(d.x, d.y, s0, t0);
	job->size = Vector4((job->ns - 1) * fc, (job->nt - 1) * fc, 1.0, 0.0);
	job->out.resize(job->ns * job->nt * 3);
	const uint64_t t_fill = OS::get_singleton()->get_ticks_usec();
	WorkerThreadPool::GroupID grp = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_sun_near_lines, job, (job->nt + 15) / 16, -1, true, SNAME("TerrainSunNear"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(grp);
	print_verbose(vformat("TerrainGenerator3D: sun shadow window %d x %d round (%.0f, %.0f): heights %.0f ms, lines %.0f ms.", job->ns, job->nt, job->centre.x, job->centre.y, (t_fill - t_start) / 1000.0, (OS::get_singleton()->get_ticks_usec() - t_fill) / 1000.0));
}

// Starts the window round p_focus when the camera has moved a quarter of it or the sun's azimuth changed.
void TerrainGenerator3D::_sun_near_update(const Vector3 &p_focus) {
	_sun_near_finish(false);
	if (!sun_shadows || !sun_shadow_window || !sky_near || sun_near_task != WorkerThreadPool::INVALID_TASK_ID || sun_azimuth_done < -100.0 || sun_heights.size() != uint32_t(sky_nx * sky_ny)) {
		return;
	}
	const Vector2 f(p_focus.x, p_focus.z);
	if (sun_near_azimuth == sun_azimuth_done && f.distance_to(sun_near_centre) < SUN_WINDOW * 0.25) {
		return;
	}
	SunNearJob *job = memnew(SunNearJob);
	job->gen = this;
	job->d = sun_dir_done;
	job->az = sun_azimuth_done;
	job->centre = f;
	const Vector2 span((sky_nx - 1) * sky_grid_cell, (sky_ny - 1) * sky_grid_cell);
	real_t s_hi = -1e30;
	for (int k = 0; k < 4; k++) {
		s_hi = MAX(s_hi, (result_rect.position + Vector2(k & 1 ? span.x : 0.0, k & 2 ? span.y : 0.0)).dot(job->d));
	}
	job->world_s_hi = s_hi;
	sun_near_job = job;
	sun_near_task = WorkerThreadPool::get_singleton()->add_native_task(&TerrainGenerator3D::_sun_near_run, job, false, SNAME("TerrainSunNear"));
}

void TerrainGenerator3D::_sun_near_finish(bool p_wait) {
	if (sun_near_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	if (!p_wait && !WorkerThreadPool::get_singleton()->is_task_completed(sun_near_task)) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_task_completion(sun_near_task);
	sun_near_task = WorkerThreadPool::INVALID_TASK_ID;
	SunNearJob *job = sun_near_job;
	sun_near_job = nullptr;
	if (job->out.size() == job->ns * job->nt * 3 && job->ns > 1) {
		Vector<uint8_t> bytes;
		bytes.resize(job->out.size() * int(sizeof(float)));
		memcpy(bytes.ptrw(), job->out.ptr(), bytes.size());
		Ref<Image> img = Image::create_from_data(job->ns, job->nt, false, Image::FORMAT_RGBF, bytes);
		if (sun_near_texture.is_valid() && sun_near_texture->get_width() == job->ns && sun_near_texture->get_height() == job->nt) {
			sun_near_texture->update(img);
		} else {
			sun_near_texture = ImageTexture::create_from_image(img);
		}
		sun_near_frame = job->frame;
		sun_near_size = job->size;
		sun_near_centre = job->centre;
		sun_near_azimuth = job->az;
		if (is_inside_tree()) {
			_publish_globals();
		}
	}
	memdelete(job);
}

// The window round p_focus now (p_wait: built before returning). Returns true when a window is shown round it.
bool TerrainGenerator3D::update_sun_focus(const Vector3 &p_focus, bool p_wait) {
	_sun_near_update(p_focus);
	_sun_near_finish(p_wait);
	return sun_near_size.z > 0.0 && Vector2(p_focus.x, p_focus.z).distance_to(sun_near_centre) < SUN_WINDOW * 0.25 && sun_near_azimuth == sun_azimuth_done;
}

void TerrainGenerator3D::set_sun_shadow_window(bool p_enable) {
	sun_shadow_window = p_enable;
	if (is_inside_tree()) {
		_publish_globals();
	}
}

Ref<Image> TerrainGenerator3D::get_sun_horizon_image() const {
	return sun_horizon_texture.is_valid() ? sun_horizon_texture->get_image() : Ref<Image>();
}

void TerrainGenerator3D::set_sun_shadows(bool p_enable) {
	sun_shadows = p_enable;
	sun_azimuth_done = -1000.0;
	if (is_inside_tree()) {
		_publish_globals();
		set_process_internal(true);
	}
}

void TerrainGenerator3D::set_sun_light(const NodePath &p_path) {
	sun_light = p_path;
	sun_light_found = ObjectID();
	sun_search_wait = 0.0;
	sun_azimuth_done = -1000.0;
}

// Follows the sun (sun_light, or the first DirectionalLight3D in the scene) a few times a second.
void TerrainGenerator3D::_sun_poll(double p_delta) {
	sun_poll_wait -= p_delta;
	sun_search_wait -= p_delta;
	if (sun_poll_wait > 0.0 || sky_nx < 2) {
		return;
	}
	sun_poll_wait = 0.2;
	DirectionalLight3D *light = nullptr;
	if (!sun_light.is_empty()) {
		light = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light));
	} else {
		light = ObjectDB::get_instance<DirectionalLight3D>(sun_light_found);
		if (!light && sun_search_wait <= 0.0) {
			sun_search_wait = 2.0;
			Node *root = get_tree() ? get_tree()->get_current_scene() : nullptr;
			if (!root) {
				root = get_tree() ? get_tree()->get_root() : nullptr;
			}
			if (root) {
				for (Node *n : get_tree()->get_nodes_in_group(SNAME("_lights_3d"))) {
					DirectionalLight3D *l = Object::cast_to<DirectionalLight3D>(n);
					if (l && l->is_visible_in_tree() && root->is_ancestor_of(l)) {
						light = l;
						break;
					}
				}
			}
			sun_light_found = light ? light->get_instance_id() : ObjectID();
		}
	}
	if (!light || !light->is_inside_tree()) {
		return;
	}
	update_sun_horizon(light->get_global_transform().basis.get_column(2).normalized());
}

// A generator leaving the tree takes its maps off the world: zero rects switch each one off in the material, so
// ground drawn later (another generator's, or none) does not read a freed terrain's geology, sky or flow.
void TerrainGenerator3D::_retire_globals() {
	if (globals_owner != get_instance_id()) {
		return;
	}
	globals_owner = ObjectID();
	for (const StringName &name : published_rects) {
		RenderingServer::get_singleton()->global_shader_parameter_set(name, Vector4());
	}
}

void TerrainGenerator3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_EXIT_TREE: {
			_nest_leave();
			_retire_globals();
			const Callable kcb = callable_mp(this, &TerrainGenerator3D::_on_karst_changed);
			if (WorldContracts::caves()->is_connected(SNAME("karst_changed"), kcb)) {
				WorldContracts::caves()->disconnect(SNAME("karst_changed"), kcb);
			}
		} break;
		case NOTIFICATION_READY:
		case NOTIFICATION_ENTER_TREE: {
			if (p_what == NOTIFICATION_ENTER_TREE) {
				// The karst's sinks and springs come and go after the ground is made (caves are cut into it): the
				// rivers are laid again where they change.
				const Callable kcb = callable_mp(this, &TerrainGenerator3D::_on_karst_changed);
				if (!WorldContracts::caves()->is_connected(SNAME("karst_changed"), kcb)) {
					WorldContracts::caves()->connect(SNAME("karst_changed"), kcb);
				}
			}
			if (p_what == NOTIFICATION_READY && generate_on_ready) {
				// Deferred: a script that builds the world generates in its own _ready first, and is left alone.
				// In the editor on the next frame, outside the deferred calls, so its progress can show.
				WorldProgress::call_soon(callable_mp(this, &TerrainGenerator3D::_auto_generate));
			}
			set_process_internal(!sky_light_source.is_empty() || sun_shadows || sky_near || spray_window || (sky_occlusion && sky_nx >= 2));
			set_notify_transform(true);
			world_centre = get_global_position();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			world_centre = get_global_position();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (sun_shadows) {
				_sun_poll(get_process_delta_time());
			}
			if (sky_near) {
				// The fine sky window follows the camera.
				Viewport *vp = get_viewport();
				Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
				if (cam) {
					update_sky_focus(cam->get_global_position());
					_sun_near_update(cam->get_global_position());
				} else {
					_sky_near_finish(false);
					_sun_near_finish(false);
				}
			}
			if (spray_window && spray_texture.is_valid() && (spray_nx > SPRAY_WINDOW || spray_ny > SPRAY_WINDOW)) {
				// The spray window follows the camera on a large world.
				Viewport *vp = get_viewport();
				Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
				if (cam) {
					_spray_window_update(cam->get_global_position());
				}
			}
			if (!sky_light_source.is_empty()) {
				_sky_light_poll(get_process_delta_time());
			}
			if (sky_occlusion) {
				_ground_albedo_poll(get_process_delta_time());
			}
			if (preview_wait >= 0.0) {
				preview_wait -= get_process_delta_time();
				if (preview_wait < 0.0) {
					preview();
				}
			}
			if (touch_wait >= 0.0) {
				touch_wait -= get_process_delta_time();
				if (touch_wait < 0.0 && apply_touch_ups() && _get_terrain_node()) {
					write_to_terrain(); // a Landscape3D reads the generator itself
				}
			}
			if (preview_wait < 0.0 && touch_wait < 0.0 && sky_light_source.is_empty() && !sun_shadows && !sky_near && !(sky_occlusion && sky_nx >= 2)) {
				set_process_internal(false);
			}
		} break;
	}
}

void TerrainGenerator3D::set_sky_occlusion(bool p_enable) {
	if (sky_occlusion == p_enable) {
		return;
	}
	sky_occlusion = p_enable;
	if (nx >= 2) {
		_bake_sky();
		_publish_globals();
	}
}

real_t TerrainGenerator3D::get_sky_visibility(const Vector3 &p_global_position) const {
	if (sky_nx < 2 || sky_vis.size() != uint32_t(sky_nx * sky_ny)) {
		return 1.0;
	}
	// Inside the fine window (a large world): its nodes, where all four round the point are held.
	if (sky_near && sky_near_lo.x != INT_MIN) {
		const real_t nxf = (p_global_position.x - result_rect.position.x) / sky_cell, nzf = (p_global_position.z - result_rect.position.y) / sky_cell;
		const int ix = int(Math::floor(nxf)), iz = int(Math::floor(nzf));
		const int lo_x = sky_near_lo.x * SKY_TILE, lo_z = sky_near_lo.y * SKY_TILE;
		if (ix >= lo_x && iz >= lo_z && ix + 1 < lo_x + SKY_WINDOW * SKY_TILE && iz + 1 < lo_z + SKY_WINDOW * SKY_TILE) {
			auto node = [&](int p_x, int p_z) {
				const int slot = Math::posmod(p_z / SKY_TILE, SKY_WINDOW) * SKY_WINDOW + Math::posmod(p_x / SKY_TILE, SKY_WINDOW);
				return real_t(sky_slots[slot].vis[(p_z % SKY_TILE) * SKY_TILE + p_x % SKY_TILE]);
			};
			const real_t fx = nxf - ix, fz = nzf - iz;
			return Math::lerp(Math::lerp(node(ix, iz), node(ix + 1, iz), fx), Math::lerp(node(ix, iz + 1), node(ix + 1, iz + 1), fx), fz);
		}
	}
	const real_t gx = CLAMP((p_global_position.x - result_rect.position.x) / sky_grid_cell, real_t(0.0), real_t(sky_nx - 1));
	const real_t gz = CLAMP((p_global_position.z - result_rect.position.y) / sky_grid_cell, real_t(0.0), real_t(sky_ny - 1));
	const int x0 = MIN(int(gx), sky_nx - 2), z0 = MIN(int(gz), sky_ny - 2);
	const real_t fx = gx - x0, fz = gz - z0;
	const float *r0 = sky_vis.ptr() + z0 * sky_nx, *r1 = r0 + sky_nx;
	return Math::lerp(Math::lerp(real_t(r0[x0]), real_t(r0[x0 + 1]), fx), Math::lerp(real_t(r1[x0]), real_t(r1[x0 + 1]), fx), fz);
}

// One layer of the sky texture: RGBA half of harmonics 4 * p_layer onwards (the last layer holds one).
Ref<Image> TerrainGenerator3D::get_sky_image(int p_layer) const {
	const int n = sky_nx * sky_ny;
	ERR_FAIL_INDEX_V(p_layer, 3, Ref<Image>());
	if (sky_nx < 2 || sky_sh.size() != uint32_t(n * SKY_SH)) {
		return Ref<Image>();
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * 4 * sizeof(float));
	float *w = reinterpret_cast<float *>(bytes.ptrw());
	for (int i = 0; i < n; i++) {
		for (int k = 0; k < 4; k++) {
			const int c = p_layer * 4 + k;
			w[i * 4 + k] = c < SKY_SH ? sky_sh[i * SKY_SH + c] : 0.0f;
		}
	}
	Ref<Image> img = Image::create_from_data(sky_nx, sky_ny, false, Image::FORMAT_RGBAF, bytes);
	img->convert(Image::FORMAT_RGBAH);
	return img;
}

Ref<Image> TerrainGenerator3D::get_spray_image() const {
	if (!_spray_ok()) {
		return Ref<Image>();
	}
	return _spray_image(0, 0, spray_nx, spray_ny);
}

real_t TerrainGenerator3D::get_spray_potential(const Vector3 &p_global_position) const {
	if (!_spray_ok()) {
		return 0.0;
	}
	const Vector3 &local = p_global_position; // the generator's grid is in world x z, as get_rock_hardness
	const real_t fx = CLAMP((local.x - result_rect.position.x) / spray_cell, real_t(0.0), real_t(spray_nx - 1));
	const real_t fz = CLAMP((local.z - result_rect.position.y) / spray_cell, real_t(0.0), real_t(spray_ny - 1));
	const int x = MIN(int(fx), spray_nx - 2), z = MIN(int(fz), spray_ny - 2);
	const real_t tx = fx - x, tz = fz - z;
	const real_t a = Math::lerp(real_t(_spray_cell(x, z)), real_t(_spray_cell(x + 1, z)), tx);
	const real_t b = Math::lerp(real_t(_spray_cell(x, z + 1)), real_t(_spray_cell(x + 1, z + 1)), tx);
	return Math::lerp(a, b, tz);
}

// How much of the geometric erosion detail each grid node keeps (_ground_detail's fades for water, alluvium, scree and
// the coastal strip), so the detail normal in materials fades in the same places (an unset global reads white: full
// detail).
void TerrainGenerator3D::_bake_detail_keep() {
	const int n = nx * ny;
	if (n <= 0 || heights.size() != uint32_t(n)) {
		detail_keep_texture.unref();
		return;
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * sizeof(float));
	float *w = reinterpret_cast<float *>(bytes.ptrw());
	for (int i = 0; i < n; i++) {
		const Vector3 p = _cell_position(i);
		double keep = _water_fade(p.x, p.z);
		if (result_deposition && alluvium_reach.size() == uint32_t(n)) {
			const double sd = CLAMP(double(alluvium_reach[i]) / ALLUVIUM_FADE, 0.0, 1.0);
			keep *= 1.0 - sd * sd * (3.0 - 2.0 * sd);
		}
		{
			// Scree (talus or shed scree) smooths it away, as in _ground_detail.
			double sd = talus.size() == uint32_t(n) ? CLAMP(double(talus[i]), 0.0, 1.0) : 0.0;
			if (scree_cover.size() == uint32_t(n)) {
				sd = MAX(sd, CLAMP(double(scree_cover[i]) / 0.5, 0.0, 1.0));
			}
			keep *= 1.0 - sd * sd * (3.0 - 2.0 * sd);
		}
		if (has_sea) {
			const double t = CLAMP((double(heights[i]) - double(result_min) - 0.5) / 5.5, 0.0, 1.0);
			keep *= t * t * (3.0 - 2.0 * t);
		}
		w[i] = float(keep);
	}
	const Ref<Image> img = Image::create_from_data(nx, ny, false, Image::FORMAT_RF, bytes);
	if (detail_keep_texture.is_valid() && detail_keep_texture->get_width() == nx && detail_keep_texture->get_height() == ny) {
		detail_keep_texture->update(img);
	} else {
		detail_keep_texture = ImageTexture::create_from_image(img);
	}
}

String TerrainGenerator3D::get_geology_shader_code() {
	String c;
	c += "// Geology from TerrainGenerator3D (TerrainGenerator3D.get_geology_shader_code()).\n";
	c += "// terrain_geology(p) = (soil depth m, or -1..0 on beach sand; rock exposure 0..1, talus 0..1 or -1..0 moraine till, log10 drainage area m2)\n";
	c += "global uniform sampler2D terrain_geology_map;\n";
	c += "global uniform vec4 terrain_geology_rect;\n";
	c += "global uniform sampler2D terrain_dune_cover_map;\n";
	c += "global uniform vec4 terrain_dune_cover_rect; // zero: no dunes\n\n";
	c += "// The dunes' loose sand share 0..1 on their own grid (full at 20 cm); 0 off the dunes.\n";
	c += "float terrain_dune_cover(vec3 world_pos) {\n";
	c += "	if (terrain_dune_cover_rect.z <= 0.0) {\n";
	c += "		return 0.0;\n";
	c += "	}\n";
	c += "	vec2 dg = (world_pos.xz - terrain_dune_cover_rect.xy) / terrain_dune_cover_rect.zw;\n";
	c += "	if (any(lessThan(dg, vec2(0.0))) || any(greaterThan(dg, vec2(1.0)))) {\n";
	c += "		return 0.0;\n";
	c += "	}\n";
	c += "	vec2 ds = vec2(textureSize(terrain_dune_cover_map, 0));\n";
	c += "	return textureLod(terrain_dune_cover_map, (dg * (ds - 1.0) + 0.5) / ds, 0.0).r;\n";
	c += "}\n\n";
	c += "vec4 terrain_geology(vec3 world_pos) {\n";
	c += "	// Texel centres are the grid nodes at the rectangle's corners.\n";
	c += "	vec2 size = vec2(textureSize(terrain_geology_map, 0));\n";
	c += "	vec2 g = clamp((world_pos.xz - terrain_geology_rect.xy) / terrain_geology_rect.zw, 0.0, 1.0);\n";
	c += "	vec4 r = textureLod(terrain_geology_map, (g * (size - 1.0) + 0.5) / size, 0.0);\n";
	c += "	// The dunes' sand on their own finer grid, so a hummock's top is sand and not the soil round it.\n";
	c += "	float d = terrain_dune_cover(world_pos);\n";
	c += "	if (d > 0.0) {\n";
	c += "		r.x = -max(max(-r.x, 0.0), d);\n";
	c += "	}\n";
	c += "	return r;\n";
	c += "}\n";
	// Rills and gullies from the tile erosion's droplet flow (docs/ideas/terrain-material.md, "Rills and gullies").
	c += R"(
// terrain_gully(p, ny) = (channel floor 0..1, deposit m) from TerrainGenerator3D's droplet erosion; ny the heightfield
// normal's y. A channel holds where the slope-area index A S^2 passes a threshold (Montgomery and Dietrich 1988, 1992)
// and the flow is concentrated: A from the droplets' flow (cells upslope, roughly) times the cell's area, S the slope's
// tangent. The threshold is set above the papers' 25 to 250 m2 because the droplets' flow overstates the area on
// steep ground (at 250 m2 nearly every mountain flank read as one channel). Off on gentle ground: valley floors are
// the rivers' own.
global uniform sampler2D terrain_tile_flow_map : filter_linear, repeat_disable;
global uniform vec4 terrain_tile_flow_rect;
vec2 terrain_gully(vec3 world_pos, float ny) {
	if (terrain_tile_flow_rect.z <= 0.0) {
		return vec2(0.0);
	}
	vec2 size = vec2(textureSize(terrain_tile_flow_map, 0));
	vec2 g = clamp((world_pos.xz - terrain_tile_flow_rect.xy) / terrain_tile_flow_rect.zw, 0.0, 1.0);
	vec2 uv = (g * (size - 1.0) + 0.5) / size;
	vec2 f = textureLod(terrain_tile_flow_map, uv, 0.0).rg;
	float cell = terrain_tile_flow_rect.z / max(size.x - 1.0, 1.0);
	float s = sqrt(max(1.0 - ny * ny, 0.0)) / max(ny, 0.05);
	float idx = f.r * cell * cell * s * s;
	// Concentration: the flow against its mean three cells out. Hillslope flow is near the mean (sheet wash between
	// the channels); a channel carries several times its banks'.
	vec2 o = 3.0 / size;
	float m = 0.25 * (textureLod(terrain_tile_flow_map, uv + vec2(o.x, 0.0), 0.0).r + textureLod(terrain_tile_flow_map, uv - vec2(o.x, 0.0), 0.0).r
			+ textureLod(terrain_tile_flow_map, uv + vec2(0.0, o.y), 0.0).r + textureLod(terrain_tile_flow_map, uv - vec2(0.0, o.y), 0.0).r);
	float conc = f.r / max(m, 0.01);
	return vec2(smoothstep(300.0, 1200.0, idx) * smoothstep(1.5, 3.0, conc) * (1.0 - smoothstep(0.97, 0.995, ny)), f.g);
}
)";
	return c;
}

String TerrainGenerator3D::get_sand_shader_code() {
	String c;
	c += "// Interdune floors from TerrainGenerator3D (TerrainGenerator3D.get_sand_shader_code()): 0..1 on the dune fields\n";
	c += "// (1 the floor between dunes), below 0 off them or with no generator.\n";
	c += "global uniform sampler2D terrain_sand_interdune_map;\n";
	c += "global uniform vec4 terrain_sand_interdune_rect;\n";
	c += "global uniform vec4 terrain_sand_wind; // the dune-building wind, x and z (unit)\n\n";
	c += "float terrain_sand_interdune(vec3 world_pos) {\n";
	c += "	if (terrain_sand_interdune_rect.z <= 0.0) {\n";
	c += "		return -1.0;\n";
	c += "	}\n";
	c += "	vec2 size = vec2(textureSize(terrain_sand_interdune_map, 0));\n";
	c += "	vec2 g = clamp((world_pos.xz - terrain_sand_interdune_rect.xy) / terrain_sand_interdune_rect.zw, 0.0, 1.0);\n";
	c += "	return textureLod(terrain_sand_interdune_map, (g * (size - 1.0) + 0.5) / size, 0.0).r;\n";
	c += "}\n";
	return c;
}

// The detail filter's slope law (TerrainErosionFilter::gradient) as shader code, for normals below the vertex spacing:
// octaves continuing below the ones in the geometry, with this node's seed, depth, gully weight and heights baked in.
String TerrainGenerator3D::get_detail_shader_code() const {
	const uint32_t s0 = uint32_t(seed) * 0x2545F491u + 1u;
	const double lac = 2.0;
	const double start = detail_wavelength / TerrainDMath::pow(lac, double(MAX(detail_octaves, 0)));
	String c;
	c += "// Erosion detail below the vertex spacing (TerrainGenerator3D.get_detail_shader_code()): the slope of the\n";
	c += "// detail filter's next octaves, added to the surface normal. terrain_detail_normal(world_pos, world_normal,\n";
	c += "// octaves, footprint) returns the new world normal; footprint is the pixel size in metres (octaves shorter than\n";
	c += "// about four pixels fade out), 0 for none.\n";
	c += vformat("const uint TD_SEED = %du;\n", int64_t(s0));
	c += vformat("const int TD_FIRST_OCTAVE = %d;\n", MAX(detail_octaves, 0));
	c += vformat("const float TD_WAVELENGTH = %.6f;\n", start);
	c += vformat("const float TD_DEPTH = %.6f;\n", double(detail_depth));
	c += vformat("const float TD_GULLY = %.6f;\n", MAX(double(detail_gully_weight), 1e-3));
	c += vformat("const float TD_REACH = %.6f;\n", double(detail_reach));
	c += vformat("const float TD_ASSUMED = %.6f;\n", double(detail_assumed_slope));
	c += vformat("const float TD_VALLEY = %.3f;\n", double(result_min));
	c += vformat("const float TD_PEAK = %.3f;\n", double(MAX(result_max, result_min + 1.0f)));
	// The grid rectangle (first to last node) of the map of where the geometric detail fades (alluvium, water,
	// coast), published as terrain_detail_keep_map (1 = full detail).
	c += vformat("const vec4 TD_RECT = vec4(%.3f, %.3f, %.3f, %.3f);\n", double(result_rect.position.x), double(result_rect.position.y), double(MAX(nx - 1, 1) * result_cell), double(MAX(ny - 1, 1) * result_cell));
	c += "global uniform sampler2D terrain_detail_keep_map;\n";
	c += "global uniform sampler2D terrain_ice_flow : hint_default_black, filter_linear;\n";
	c += "global uniform vec4 terrain_ice_flow_rect;\n";
	c += R"GLSL(
uint td_hash(uint x, uint z, uint s) {
	uint h = (x * 0x8DA6B343u) ^ (z * 0xD8163841u) ^ (s * 0xCB1AB31Fu);
	h ^= h >> 16u;
	h *= 0x7FEB352Du;
	h ^= h >> 15u;
	h *= 0x846CA68Bu;
	h ^= h >> 16u;
	return h;
}

float td_ease_out(float t) {
	float v = 1.0 - clamp(t, 0.0, 1.0);
	return 1.0 - v * v;
}

vec2 td_gradient(vec2 p, float h, vec2 g, int octaves, float footprint, float lambda0) {
	vec2 r = vec2(0.0);
	float slope = length(g);
	if (slope < 1e-6) {
		return r;
	}
	vec2 st = g / slope * TD_ASSUMED;
	float fade = clamp((h - TD_VALLEY) / (TD_PEAK - TD_VALLEY), 0.0, 1.0) * 2.0 - 1.0;
	float mask = td_ease_out(slope / 0.5);
	float lambda = lambda0;
	vec2 fd = vec2(0.0);
	vec2 md = vec2(0.0);
	for (int o = 0; o < octaves; o++) {
		float sl = length(st);
		if (sl < 1e-6) {
			break;
		}
		vec2 t = vec2(-st.y, st.x) / sl;
		vec2 f = p / lambda;
		vec2 fi = floor(f);
		float c = 0.0;
		float s = 0.0;
		float ws = 0.0;
		vec2 dc = vec2(0.0);
		vec2 ds = vec2(0.0);
		vec2 dw = vec2(0.0);
		uint oseed = TD_SEED + uint(TD_FIRST_OCTAVE + o) * 0x9E3779B9u;
		for (int j = -2; j <= 2; j++) {
			for (int i = -2; i <= 2; i++) {
				vec2 cell = fi + vec2(float(i), float(j));
				uint hs = td_hash(uint(int(cell.x)), uint(int(cell.y)), oseed);
				vec2 piv = cell + vec2(float(hs & 0xffffu), float(hs >> 16u)) / 65536.0;
				vec2 d = f - piv;
				float w1 = 1.0 - dot(d, d) / 2.25;
				if (w1 <= 0.0) {
					continue;
				}
				float w = w1 * w1 * w1;
				vec2 gw = 3.0 * w1 * w1 * (-2.0 * d / 2.25);
				float ph = dot(d, t) * 6.2831853;
				float cp = cos(ph);
				float sp = sin(ph);
				c += w * cp;
				s += w * sp;
				ws += w;
				dc += gw * cp - w * sp * 6.2831853 * t;
				ds += gw * sp + w * cp * 6.2831853 * t;
				dw += gw;
			}
		}
		if (ws <= 0.0) {
			break;
		}
		c /= ws;
		s /= ws;
		dc = (dc / ws - c * dw / ws) / lambda;
		ds = (ds / ws - s * dw / ws) / lambda;
		// Drawn per pixel the detail's slope is the normal, so every place the slope jumps shows as a hard edge in
		// the light: the normalisation by max(len, 0.5) is rounded over 0.3 (polynomial smooth maximum), and the
		// gully creases (abs(s), the sign of s) over 0.15 below.
		float len = sqrt(c * c + s * s);
		float hm = clamp(0.5 + (len - 0.5) / 0.3, 0.0, 1.0);
		float den = mix(0.5, len, hm) + 0.15 * hm * (1.0 - hm);
		vec2 dl = len > 1e-6 ? (c * dc + s * ds) / len : vec2(0.0);
		dc = (dc - c * dl * hm / den) / den;
		ds = (ds - s * dl * hm / den) / den;
		c /= den;
		s /= den;
		float raw = c * TD_GULLY;
		float faded = fade + (raw - fade) * mask;
		fd = fd * (1.0 - mask) + mask * TD_GULLY * dc + (raw - fade) * md;
		// Octaves fade out between eight and four pixels a wavelength (no shimmer).
		float aa = footprint > 0.0 ? clamp(2.0 - 8.0 * footprint / lambda, 0.0, 1.0) : 1.0;
		// Gullies under a few metres are not the eroded ground's own shape (its clods and stones are the layers'):
		// drawn as light alone they were parallel ripples and pale islands with dark rims.
		aa *= smoothstep(1.5, 4.0, lambda);
		r += aa * fd * TD_DEPTH / TD_GULLY * lambda;
		fade = faded;
		float m0 = clamp(mask, 0.0, 1.0);
		float reach = 1.0 - pow(1.0 - m0, TD_REACH);
		float dreach = TD_REACH * pow(max(1.0 - m0, 0.0), TD_REACH - 1.0);
		float sq = sqrt(s * s + 0.0225);
		float sgn = s / sq;
		float as = sq - 0.15;
		float e = td_ease_out(as);
		float de = as < 1.0 ? 2.0 * (1.0 - as) * sgn : 0.0;
		md = dreach * md * e + reach * de * ds;
		mask = reach * e;
		st += -sgn * TD_DEPTH * 6.2831853 * t;
		lambda /= 2.0;
	}
	return r;
}

vec2 terrain_detail_gradient(vec2 p, float h, vec2 g, int octaves, float footprint) {
	return td_gradient(p, h, g, octaves, footprint, TD_WAVELENGTH);
}

vec3 terrain_detail_normal(vec3 world_pos, vec3 world_normal, int octaves, float footprint) {
	// The detail is a heightfield's (gullies on slopes, looked up by x and z): on faces past about 60 degrees a
	// lookup by x and z runs down the face as vertical streaks, so it fades out there (the material's own rock
	// texture, projected on the face, carries the detail).
	float face = smoothstep(0.35, 0.55, world_normal.y);
	vec2 size = vec2(textureSize(terrain_detail_keep_map, 0));
	vec2 u = clamp((world_pos.xz - TD_RECT.xy) / TD_RECT.zw, 0.0, 1.0);
	float keep = clamp(textureLod(terrain_detail_keep_map, (u * (size - 1.0) + 0.5) / size, 0.0).r, 0.0, 1.0);
	// Steep faces far off: the same gully detail drawn in the face's own plane (triplanar projection, the planes
	// facing x and z blended by the normal; Golus 2017, "Normal Mapping for a Triplanar Shader"), so its gullies run
	// down the fall line as couloirs and ribs do on real rock walls. A heightfield's vertices stretch down a steep
	// face and the rock texture is under a pixel there, so without it a far wall drew as smooth, streaked plaster.
	// Near, the rock texture and the cliff relief carry the face, so it fades in from a footprint of 3 cm.
	float wall = (1.0 - face) * keep * smoothstep(0.03, 0.25, footprint);
	vec3 wall_n = world_normal;
	if (wall > 0.0) {
		vec2 an = world_normal.xz * world_normal.xz;
		an *= an;
		an /= max(an.x + an.y, 1e-6);
		vec3 dn = vec3(0.0);
		for (int a = 0; a < 2; a++) {
			float wa = a == 0 ? an.x : an.y;
			if (wa < 0.02) {
				continue;
			}
			// Plane coordinates (across, up): the gullies follow the plane's up axis, couloirs from 32 times the
			// detail's first wavelength down (about 250 m, as wide as couloirs on big walls).
			vec2 q = a == 0 ? vec2(world_pos.z, world_pos.y) : vec2(world_pos.x, world_pos.y);
			vec2 d = td_gradient(q, world_pos.y, vec2(0.0, 1.0), octaves + 5, footprint, TD_WAVELENGTH * 32.0);
			d *= inversesqrt(1.0 + dot(d, d) / 0.1225);
			dn += wa * (a == 0 ? vec3(0.0, -d.y, -d.x) : vec3(-d.x, -d.y, 0.0));
		}
		wall_n = normalize(world_normal + wall * dn);
	}
	if (face <= 0.0 || keep <= 0.0) {
		return wall_n;
	}
	vec2 g = -world_normal.xz / max(world_normal.y, 1e-3);
	vec2 d = face * keep * terrain_detail_gradient(world_pos.xz, world_pos.y, g, octaves, footprint);
	// The octaves below the vertex spacing keep the geometry's depth ratio, so their slopes add up (0.5 an octave):
	// 30 to 50 degrees of tilt on gentle ground, faces turned from a 30 degree sun as dark blotches. Rills and
	// gullies that small hold walls of about 20 degrees in soil (the slope saturates softly there, never clipped).
	d *= inversesqrt(1.0 + dot(d, d) / 0.1225);
	if (terrain_ice_flow_rect.z > 0.0) {
		// Ice-worn rock (roches moutonnees; Glasser and Bennett 2004, Hallet 1996): the ice abrades the faces
		// that meet it smooth and quarries the faces it leaves, so along the flow the up-flow slopes of the
		// detail soften and the down-flow slopes steepen; fine striations run with the flow.
		vec2 iu = clamp((world_pos.xz - terrain_ice_flow_rect.xy) / terrain_ice_flow_rect.zw, 0.0, 1.0);
		vec2 isz = vec2(textureSize(terrain_ice_flow, 0));
		vec4 ice = textureLod(terrain_ice_flow, (iu * (isz - 1.0) + 0.5) / isz, 0.0);
		float wear = ice.b;
		vec2 f = ice.rg * 2.0 - 1.0;
		float fl = length(f);
		if (wear > 0.0 && fl > 0.1) {
			f /= fl;
			float a = dot(d, f); // > 0: the detail rises along the flow, a face meeting the ice
			float a2 = a > 0.0 ? a * (1.0 - 0.7 * wear) : a * (1.0 + 0.8 * wear);
			d += f * (a2 - a);
			vec2 fp = vec2(-f.y, f.x);
			float sl = 0.35; // m between striations
			float aa = footprint > 0.0 ? clamp(2.0 - 8.0 * footprint / sl, 0.0, 1.0) : 1.0;
			float ph = dot(world_pos.xz, fp) * 6.2831853 / sl + 3.0 * sin(dot(world_pos.xz, f) * 0.7);
			d += fp * (0.06 * wear * aa * face * keep * cos(ph));
		}
	}
	vec3 flat_n = normalize(vec3(-(g.x + d.x), 1.0, -(g.y + d.y)));
	return face < 1.0 ? normalize(flat_n + wall_n - world_normal) : flat_n;
}
)GLSL";
	return c;
}

// Below each meandered reach the river's routed course is cut down to the channel's bed and falls gently on (a
// millimetre per metre at least) to its mouth, so the water never climbs out of the channel or stops against a rise
// on the way (a beach berm at the mouth). The cut follows the routed cells smoothed as get_rivers() smooths them, so
// it lies under the water's own points.
void TerrainGenerator3D::_cut_tails() {
	const int n = nx * ny;
	if (channels.is_empty() || river_receivers.size() != uint32_t(n) || channel_of_cell.size() != uint32_t(n)) {
		return;
	}
	const uint32_t count = channels.size();
	bool any = false;
	for (uint32_t ci = 0; ci < count; ci++) {
		if (!channels[ci].reach || channels[ci].foot_cell < 0) {
			continue;
		}
		// Down the routed course while it stays on the channel, keeping two cells behind for the smoothing.
		LocalVector<int> chain;
		int q = channels[ci].foot_cell;
		for (int guard = 0; guard < n; guard++) {
			chain.push_back(q);
			const int r = river_receivers[q];
			if (r < 0 || r == q || channel_of_cell[r] != int32_t(ci)) {
				break;
			}
			q = r;
		}
		const int e = int(chain.size()) - 1;
		for (int guard = 0; guard < 400; guard++) {
			const int r = river_receivers[q];
			if (r < 0 || r == q) {
				break;
			}
			chain.push_back(r);
			if (water_body.size() == uint32_t(n) && water_body[r] != 0) {
				break; // the river ends in the sea or a lake
			}
			q = r;
		}
		if (int(chain.size()) - e < 2) {
			continue;
		}
		const int s0 = MAX(e - 2, 0);
		LocalVector<Vector2> tp;
		for (int k = s0; k < int(chain.size()); k++) {
			const Vector3 p = _cell_position(chain[k]);
			tp.push_back(Vector2(p.x, p.z));
		}
		for (int pass = 0; pass < 2; pass++) {
			LocalVector<Vector2> sm;
			sm = tp;
			for (uint32_t k = 1; k + 1 < tp.size(); k++) {
				sm[k] = (tp[k - 1] + tp[k] * 2.0f + tp[k + 1]) * 0.25f;
			}
			tp = sm;
		}
		const Channel &rc = channels[ci];
		Channel t;
		t.half_width = rc.half_width;
		t.points.push_back(rc.points[rc.points.size() - 1]);
		t.bed.push_back(rc.bed[rc.bed.size() - 1]);
		t.dep.push_back(rc.dep[rc.dep.size() - 1]);
		real_t bed = t.bed[0];
		for (uint32_t k = uint32_t(e - s0 + 1); k < tp.size(); k++) {
			const real_t g = _ground(tp[k].x, tp[k].y);
			bed = MIN(g, bed - 0.001f * tp[k].distance_to(t.points[t.points.size() - 1]));
			t.points.push_back(tp[k]);
			t.bed.push_back(bed);
			t.dep.push_back(MAX(g - bed, real_t(0.0)));
		}
		if (t.points.size() >= 2) {
			channels.push_back(std::move(t));
			any = true;
		}
	}
	if (any) {
		_bucket_channels();
	}
}

// A cut reach's planform (_cut_river_channels): rivers off the meandered floors followed the routing grid, dead straight
// for hundreds of metres. Natural channels wind at about 11 bankfull widths a wavelength measured along the valley
// (Leopold and Wolman 1960, lambda = 10.9 W^1.01; Finotello et al. 2024, Nature Communications 15:1968, find 7.7 to
// 12.8 B^0.98 over 54 rivers), with a sinuosity set by the valley's gradient: Rosgen's (1994, Catena 22) stream types,
// under 1.2 on steep step-pool reaches (A, 4-10 %), about 1.2 on riffle reaches (B, 2-4 %) and 1.4 and up on gentle
// alluvial ones (C and E, under 2 %). The course is a Kinoshita curve (Kinoshita 1961; Parker, Diplas and Akiyama
// 1983; Abad and Garcia 2009): its direction swings with the distance along the channel as
// theta = w sin(phi) + w^3 (Js cos(3 phi) - Jf sin(3 phi)), the sine-generated curve of Langbein and Leopold (1966)
// with the upstream skew and flattening real bends show (Js 1/32, Jf 1/192, Kinoshita's own), w the swing that gives
// the sinuosity, phi run on along the channel at an intrinsic wavelength of the sinuosity times the valley one. The
// curve is walked along the routed course and its offset across it, about its own centre line, is the move. The bend
// is held back where the valley floor has no room (the ground at the bend rising over the channel's bankfull depth)
// and at the reach's ends, which stay where its neighbours meet it. Points are the routing grid's: a wavelength under
// four of them is not drawn.
void TerrainGenerator3D::_river_planform(const LocalVector<Vector2> &p_pts, const LocalVector<Vector2> &p_perp, const LocalVector<int> &p_pick, int p_r, const LocalVector<real_t> &p_width, const LocalVector<real_t> &p_s, LocalVector<real_t> &r_off, int p_sub, LocalVector<real_t> &r_sub) const {
	const int cm = int(p_pts.size());
	if (cm < 6) {
		return;
	}
	const real_t spacing = p_s[cm - 1] / real_t(cm - 1);
	static constexpr real_t JS = 1.0f / 32.0f, JF = 1.0f / 192.0f;
	auto theta_at = [](real_t w, real_t phi) {
		return w * Math::sin(phi) + w * w * w * (JS * Math::cos(3.0f * phi) - JF * Math::sin(3.0f * phi));
	};
	// The sinuosity of a Kinoshita curve of swing w: its length over its run along the axis, over a period.
	auto sinuosity = [&](real_t w) {
		real_t run = 0.0;
		for (int i = 0; i < 128; i++) {
			run += Math::cos(theta_at(w, (real_t(i) + 0.5f) * real_t(Math::TAU) / 128.0f));
		}
		return run > 1e-3f ? 128.0f / run : real_t(1e3);
	};
	// The swing for a sinuosity, by bisection (sinuosity grows with w up to a looped bend at about 2.2 rad).
	auto swing_for = [&](real_t p) {
		real_t lo = 0.0, hi = 1.5;
		for (int i = 0; i < 24; i++) {
			const real_t mid = 0.5f * (lo + hi);
			(sinuosity(mid) < p ? lo : hi) = mid;
		}
		return 0.5f * (lo + hi);
	};
	LocalVector<Vector2> base;
	base.resize(cm);
	for (int q = 0; q < cm; q++) {
		base[q] = p_pts[q] + p_perp[q] * real_t(p_pick[q] - p_r);
	}
	// The swing each point's slope asks for (none where the wavelength is under four points).
	LocalVector<real_t> swing, lam;
	swing.resize(cm);
	lam.resize(cm);
	for (int q = 0; q < cm; q++) {
		const real_t lambda = 10.9f * Math::pow(MAX(p_width[q], real_t(0.1)), real_t(1.01));
		lam[q] = lambda;
		swing[q] = 0.0;
		if (lambda < 4.0f * spacing) {
			continue;
		}
		// The valley's gradient over about a wavelength of the ground under the course.
		const int span = MAX(int(Math::round(0.5f * lambda / spacing)), 1);
		const int q0 = MAX(q - span, 0), q1 = MIN(q + span, cm - 1);
		const float g0 = _ground(base[q0].x, base[q0].y), g1 = _ground(base[q1].x, base[q1].y);
		const real_t len = MAX(p_s[q1] - p_s[q0], real_t(1.0));
		const real_t slope = (Math::is_finite(g0) && Math::is_finite(g1)) ? MAX(real_t(g0 - g1), real_t(0.0)) / len : real_t(0.1);
		real_t target;
		if (slope < 0.015f) {
			target = 1.4f;
		} else if (slope < 0.025f) {
			target = Math::lerp(real_t(1.4), real_t(1.2), (slope - 0.015f) / 0.01f);
		} else if (slope < 0.035f) {
			target = 1.2f;
		} else if (slope < 0.045f) {
			target = Math::lerp(real_t(1.2), real_t(1.0), (slope - 0.035f) / 0.01f);
		} else {
			target = 1.0f;
		}
		swing[q] = target > 1.001f ? swing_for(target) : real_t(0.0);
	}
	// The curve walked along the course: eight steps per drawn point (p_sub of them between grid points), each a run dx
	// along the axis taking dx / cos(theta) of channel, the phase moving on by that over the intrinsic wavelength
	// (sinuosity times the valley's).
	const int sub = MAX(p_sub, 1);
	LocalVector<real_t> y, ys;
	y.resize(cm);
	ys.resize((cm - 1) * sub + 1);
	ys[0] = 0.0;
	const uint32_t h = hash_murmur3_one_32(uint32_t(seed) * 0x9E3779B1u, hash_murmur3_one_32(uint32_t(Math::round(base[0].x)) * 73856093u ^ uint32_t(Math::round(base[0].y)) * 19349663u));
	real_t phi = real_t(h & 0xFFFF) / 65536.0f * real_t(Math::TAU);
	real_t yy = 0.0;
	y[0] = 0.0;
	for (int q = 1; q < cm; q++) {
		const int nsteps = 8 * sub;
		const real_t dx = (p_s[q] - p_s[q - 1]) / real_t(nsteps);
		for (int i = 0; i < nsteps; i++) {
			const real_t f = (real_t(i) + 0.5f) / real_t(nsteps);
			const real_t w = Math::lerp(swing[q - 1], swing[q], f);
			const real_t ell = Math::lerp(lam[q - 1], lam[q], f) * (w > 0.0f ? sinuosity(w) : real_t(1.0));
			const real_t th = theta_at(w, phi);
			const real_t ds = dx / MAX(Math::cos(th), real_t(0.2));
			yy += ds * Math::sin(th);
			phi += real_t(Math::TAU) * ds / ell;
			if ((i + 1) % 8 == 0) {
				ys[(q - 1) * sub + (i + 1) / 8] = yy;
			}
		}
		y[q] = yy;
	}
	// About the curve's own centre line: the mean over a wavelength (the walk starts at a random phase, so its offset
	// is not centred on the course).
	LocalVector<real_t> off;
	off.resize(cm);
	for (int q = 0; q < cm; q++) {
		const real_t half = 0.5f * lam[q];
		real_t sum = 0.0, wsum = 0.0;
		for (int t = q; t >= 0 && p_s[q] - p_s[t] <= half; t--) {
			sum += y[t];
			wsum += 1.0f;
		}
		for (int t = q + 1; t < cm && p_s[t] - p_s[q] <= half; t++) {
			sum += y[t];
			wsum += 1.0f;
		}
		off[q] = y[q] - sum / wsum;
	}
	// Room on the valley floor: the bend may not climb the side past the channel's bankfull depth (width / 12.1,
	// Parker et al. 2007).
	LocalVector<real_t> keepv;
	keepv.resize(cm);
	for (int q = 0; q < cm; q++) {
		const real_t dep = p_width[q] / 12.1f;
		const float gc = _ground(base[q].x, base[q].y);
		real_t keep = 1.0;
		for (int t = 0; t < 4 && Math::abs(off[q] * keep) > 0.5f; t++) {
			const Vector2 at = base[q] + p_perp[q] * (off[q] * keep);
			const float ga = _ground(at.x, at.y);
			if (Math::is_finite(ga) && Math::is_finite(gc) && ga <= gc + dep) {
				break;
			}
			keep *= 0.5f;
		}
		keepv[q] = keep;
	}
	// The hold eased along the course (a bend is held back as a whole, not point by point), and to nothing over half a
	// wavelength at the reach's ends.
	LocalVector<real_t> hold;
	hold.resize(cm);
	for (int q = 0; q < cm; q++) {
		const int a = MAX(q - 2, 0), b = MIN(q + 2, cm - 1);
		real_t m = 1e30f;
		for (int t = a; t <= b; t++) {
			m = MIN(m, keepv[t]);
		}
		const real_t end = MIN(p_s[q], p_s[cm - 1] - p_s[q]);
		const real_t taper = real_t(Math::smoothstep(0.0, double(0.5f * lam[q]), double(end)));
		hold[q] = m * taper;
		r_off[q] = off[q] * hold[q];
	}
	// The same at the drawn points between: the curve's own offset about the centre line, the centre and the hold
	// eased between grid points.
	r_sub.resize((cm - 1) * sub + 1);
	for (int j = 0; j < int(r_sub.size()); j++) {
		const int q = MIN(j / sub, cm - 2);
		const real_t f = real_t(j - q * sub) / real_t(sub);
		const real_t centre = Math::lerp(y[q] - off[q], y[q + 1] - off[q + 1], f);
		r_sub[j] = (ys[j] - centre) * Math::lerp(hold[q], hold[q + 1], f);
	}
}

// Every river the water draws (water_river_min_area and up) runs in a channel of its own, as the meandered reaches
// do: on the grid it is only a valley line a cell or more across, and its water lay on the ground's detail, rising
// over each bump. The channel takes the width the water reaches in its highest month (a bankfull channel carries
// the floods: it is at least as wide as any monthly mean) and a bankfull depth from the single-thread gravel-bed
// relations of Parker et al. 2007 (JGR 112, F04005, eqs. 10a-b): width over depth is 4.63 / 0.382 = 12.1 times
// Q^0.067 in the discharge made dimensionless by the bed's median grain, which the generator does not know (that
// factor is left out: about 1.5 to 2.5 over their data, so these channels are on the deep side). Their reaches are 5 m
// wide and up; a brook keeps the same ratio, centimetres deep. Parabolic across, banks easing back over a half width (_channel_target). The bed
// never rises downstream: the closest such profile to the ground less the depth, falling at least RIVER_MIN_SLOPE a
// metre, and the mean-flow surface (0.6 of the depth over the bed, as on the meandered reaches)
// never rises either; in the last reach to the sea or a lake it stands no lower than that water.
static constexpr real_t RIVER_MIN_SLOPE = 1.0e-4;
void TerrainGenerator3D::_cut_river_channels() {
	const int n = nx * ny;
	river_stage.clear();
	river_cut_half.clear();
	river_snap.clear();
	river_course.clear();
	river_course_to.clear();
	river_course_stage.clear();
	if (n <= 0 || river_receivers.size() != uint32_t(n) || water_body.size() != uint32_t(n)) {
		return;
	}
	const Array rv = _rivers(water_river_min_area, true, false);
	if (rv.is_empty()) {
		return;
	}
	river_stage.resize(n);
	river_cut_half.resize(n);
	river_snap.resize(n);
	river_course.resize(n);
	river_course_to.resize(n);
	river_course_stage.resize(n);
	for (int i = 0; i < n; i++) {
		river_stage[i] = Math::NaN;
		river_cut_half[i] = 0.0f;
		river_snap[i] = Vector2();
		river_course_to[i] = -1;
	}
	auto on_braid = [&](const Vector2 &p) {
		if (chan_buckets.is_empty()) {
			return false;
		}
		const int bx = int(Math::floor((p.x - result_rect.position.x) / CHANNEL_BUCKET));
		const int bz = int(Math::floor((p.y - result_rect.position.y) / CHANNEL_BUCKET));
		if (bx < 0 || bz < 0 || bx >= chan_bx || bz >= chan_bz) {
			return false;
		}
		for (int ci : chan_buckets[bz * chan_bx + bx]) {
			const Channel &ch = channels[ci];
			if (ch.braid.is_empty()) {
				continue;
			}
			for (uint32_t k = 1; k < ch.points.size(); k++) {
				const Vector2 a = ch.points[k - 1], ab = ch.points[k] - a;
				const real_t t = CLAMP((p - a).dot(ab) / MAX(ab.length_squared(), real_t(1e-6)), real_t(0.0), real_t(1.0));
				if (p.distance_to(a + ab * t) < ch.braid_half) {
					return true;
				}
			}
		}
		return false;
	};
	LocalVector<Channel> cut;
	for (int r = 0; r < rv.size(); r++) {
		const Dictionary d = rv[r];
		const PackedVector3Array pts = d["points"];
		const PackedInt32Array cells = d["cells"];
		const int m = MIN(pts.size(), cells.size());
		if (m < 2) {
			continue;
		}
		const int32_t end_body = water_body[cells[m - 1]];
		const real_t end_level = end_body == 1 ? real_t(result_min) : (end_body >= 2 ? real_t(lake_info[end_body - 2].level) : -1e30f);
		// Runs of cells the river crosses on dry ground, off the meandered and braided reaches.
		int k = 0;
		bool head = int(d["from_lake"]) < 0; // a river rising on land: its channel deepens from nothing over two widths
		while (k < m) {
			auto free_cell = [&](int q) {
				const int c = cells[q];
				return water_body[c] == 0 && (channel_of_cell.size() != uint32_t(n) || channel_of_cell[c] < 0) && !on_braid(Vector2(pts[q].x, pts[q].z));
			};
			if (!free_cell(k)) {
				k++;
				head = false;
				continue;
			}
			int e = k;
			while (e + 1 < m && free_cell(e + 1)) {
				e++;
			}
			// One cell more into the water at the mouth, so the channel opens into it.
			const int last = (e + 1 < m && water_body[cells[e + 1]] != 0) ? e + 1 : e;
			if (last - k + 1 >= 2) {
				LocalVector<Vector2> p2;
				LocalVector<real_t> wv, sv;
				real_t s = 0.0;
				for (int q = k; q <= last; q++) {
					const Vector2 p(pts[q].x, pts[q].z);
					if (!p2.is_empty()) {
						s += p.distance_to(p2[p2.size() - 1]);
					}
					real_t wmax = 0.0;
					for (int mo = 0; mo < 12; mo++) {
						wmax = MAX(wmax, river_width_coefficient * Math::sqrt(MAX(_flow(cells[q], mo), 0.0f)));
					}
					p2.push_back(p);
					wv.push_back(MAX(wmax, real_t(result_cell * 0.05f)));
					sv.push_back(s);
				}
				int cm = int(p2.size());
				// The grid cell each point stands for (a meandered reach is drawn at finer points than the grid's).
				LocalVector<int> qcell;
				qcell.resize(cm);
				for (int q = 0; q < cm; q++) {
					qcell[q] = k + q;
				}
				int dense_sub = 1; // the finer points per grid segment once a meandered reach is densified
				// The belt's smoothing disc at a point (_ground_own): half the corridor's inner width over the widest
				// point of its channel piece (48 points, as the pieces are cut below).
				auto belt_r = [&](int p_q) -> real_t {
					const int a0 = (p_q / 47) * 47, a1 = MIN(a0 + 47, cm - 1);
					real_t most = 0.0;
					for (int t = a0; t <= a1; t++) {
						most = MAX(most, wv[t]);
					}
					return 0.5f * CHANNEL_CORRIDOR_IN * 0.5f * most;
				};
				// The course onto the eroded ground's low line. The rivers were routed on the coarse grid before the
				// droplet tiles, which then cut gullies beside that line and dropped their load along it (on a steep
				// reach metres of it: the course ran along a ridge of their deposits). Each point moves across its
				// course to the lowest ground within a half width and 8 m (at most 24 m), the moves chosen together
				// (least height plus half a metre per metre of change between points, by dynamic programming) so the
				// course does not jump from one gully to the other; the run's ends stay where its neighbours meet it.
				// The meander's move off that low line (Channel.meander) and its local amplitude (Channel.belt_amp) keep
				// the belt it sweeps.
				LocalVector<Vector2> meandv;
				LocalVector<real_t> ampv;
				meandv.resize(cm);
				ampv.resize(cm);
				for (int q = 0; q < cm; q++) {
					meandv[q] = Vector2();
					ampv[q] = 0.0;
				}
				{
					real_t wmax_run = 0.0;
					for (int q = 0; q < cm; q++) {
						wmax_run = MAX(wmax_run, wv[q]);
					}
					const int R = int(MIN(Math::round(0.5f * wmax_run + 8.0f), 24.0f));
					const int S = 2 * R + 1;
					LocalVector<Vector2> perp;
					perp.resize(cm);
					for (int q = 0; q < cm; q++) {
						const Vector2 t = p2[MIN(q + 1, cm - 1)] - p2[MAX(q - 1, 0)];
						perp[q] = t.length() > 1e-4f ? Vector2(-t.y, t.x).normalized() : Vector2();
					}
					LocalVector<float> cost, acc;
					LocalVector<int> from;
					cost.resize(cm * S);
					acc.resize(cm * S);
					from.resize(cm * S);
					for (int q = 0; q < cm; q++) {
						for (int si = 0; si < S; si++) {
							const int o = si - R;
							const bool pinned = (q == 0 || q == cm - 1) && o != 0;
							const Vector2 at = p2[q] + perp[q] * real_t(o);
							const float g = _ground(at.x, at.y, belt_r(q));
							cost[q * S + si] = pinned || !Math::is_finite(g) ? 1e9f : g + 0.05f * float(Math::abs(o));
						}
					}
					for (int si = 0; si < S; si++) {
						acc[si] = cost[si];
						from[si] = si;
					}
					for (int q = 1; q < cm; q++) {
						for (int si = 0; si < S; si++) {
							float best = 1e30f;
							int bi = si;
							for (int sj = 0; sj < S; sj++) {
								const float c = acc[(q - 1) * S + sj] + 0.5f * float(Math::abs(si - sj));
								if (c < best) {
									best = c;
									bi = sj;
								}
							}
							acc[q * S + si] = best + cost[q * S + si];
							from[q * S + si] = bi;
						}
					}
					int si = R; // the last point stays (pinned)
					LocalVector<int> pick;
					pick.resize(cm);
					for (int q = cm - 1; q >= 0; q--) {
						pick[q] = si;
						si = from[q * S + si];
					}
					LocalVector<real_t> off, sub_off;
					off.resize(cm);
					for (int q = 0; q < cm; q++) {
						off[q] = 0.0;
					}
					// Points between the grid's along a meandered reach: a bend drawn through the grid's points alone
					// turned up to 50 degrees at each (eight points a wavelength), in the cut and in the water alike. The
					// curve is drawn at 24 points a wavelength (each turn under 20 degrees), up to 8 between grid points.
					real_t wmax_sub = 0.0;
					for (int q = 0; q < cm; q++) {
						wmax_sub = MAX(wmax_sub, wv[q]);
					}
					const real_t spacing_g = sv[cm - 1] / real_t(MAX(cm - 1, 1));
					const int sub = CLAMP(int(Math::ceil(spacing_g * 24.0f / (10.9f * Math::pow(MAX(wmax_sub, real_t(0.1)), real_t(1.01))))), 1, 8);
					_river_planform(p2, perp, pick, R, wv, sv, off, sub, sub_off);
					bool meandered = false;
					for (int q = 0; q < cm; q++) {
						meandered = meandered || Math::abs(off[q]) > 0.01f;
					}
					for (int q = 0; q < cm; q++) {
						const Vector2 mv = perp[q] * (real_t(pick[q] - R) + off[q]);
						const int c = cells[k + q];
						if (water_body[c] == 0) {
							river_snap[c] = mv;
						}
					}
					if (meandered && sub > 1 && sub_off.size() == uint32_t((cm - 1) * sub + 1)) {
						const int dm = (cm - 1) * sub + 1;
						LocalVector<Vector2> dp, dmv;
						LocalVector<real_t> dw;
						LocalVector<int> dq;
						dp.resize(dm);
						dmv.resize(dm);
						dw.resize(dm);
						dq.resize(dm);
						for (int j = 0; j < dm; j++) {
							const int q = MIN(j / sub, cm - 2);
							const real_t f = real_t(j - q * sub) / real_t(sub);
							const Vector2 b0 = p2[q] + perp[q] * real_t(pick[q] - R), b1 = p2[q + 1] + perp[q + 1] * real_t(pick[q + 1] - R);
							Vector2 pf = perp[q].lerp(perp[q + 1], f);
							pf = pf.length() > 1e-4f ? pf.normalized() : perp[q];
							dmv[j] = pf * sub_off[j];
							dp[j] = b0.lerp(b1, f) + dmv[j];
							dw[j] = Math::lerp(wv[q], wv[q + 1], f);
							dq[j] = k + (f < 0.5f ? q : q + 1);
						}
						// The finer points between grid cells, for the water's course (get_rivers): each cell's run to the
						// next along this reach.
						for (int q = 0; q + 1 < cm; q++) {
							const int c = cells[k + q];
							if (water_body[c] != 0) {
								continue;
							}
							LocalVector<Vector2> &run = river_course[c];
							run.clear();
							for (int i = 1; i < sub; i++) {
								run.push_back(dp[q * sub + i]);
							}
							river_course_to[c] = cells[k + q + 1];
						}
						dense_sub = sub;
						p2 = dp;
						wv = dw;
						qcell = dq;
						meandv = dmv;
						off.resize(dm);
						for (int j = 0; j < dm; j++) {
							off[j] = sub_off[j];
						}
						sv.resize(dm);
						sv[0] = 0.0;
						for (int j = 1; j < dm; j++) {
							sv[j] = sv[j - 1] + dp[j].distance_to(dp[j - 1]);
						}
						cm = dm;
						ampv.resize(cm);
					} else {
						for (int q = 0; q < cm; q++) {
							p2[q] += perp[q] * (real_t(pick[q] - R) + off[q]);
							meandv[q] = perp[q] * off[q];
						}
					}
					// The meander's local amplitude: the largest move within half a wavelength (10.9 W^1.01) along the
					// course.
					for (int q = 0; q < cm; q++) {
						const real_t half = 5.45f * Math::pow(MAX(wv[q], real_t(0.1)), real_t(1.01));
						real_t most = 0.0;
						for (int t = q; t >= 0 && sv[q] - sv[t] <= half; t--) {
							most = MAX(most, Math::abs(off[t]));
						}
						for (int t = q + 1; t < cm && sv[t] - sv[q] <= half; t++) {
							most = MAX(most, Math::abs(off[t]));
						}
						ampv[q] = most;
					}
					// Along the new course.
					for (int q = 1; q < cm; q++) {
						sv[q] = sv[q - 1] + p2[q].distance_to(p2[q - 1]);
					}
				}
				LocalVector<real_t> bed, dep;
				bed.resize(cm);
				dep.resize(cm);
				// The bed: the closest never-rising profile to the ground less the depth (pool adjacent violators, the
				// braidplains' stage rule): a bump on the floor is cut through by half its height and the pit behind it
				// half filled, a pool behind a sill, rather than the whole bump trenched down to the bed above it (a
				// canal metres deep between steep walls).
				LocalVector<real_t> val, wt;
				LocalVector<int> len;
				for (int q = 0; q < cm; q++) {
					real_t dq = wv[q] / 12.1f;
					if (head) {
						const real_t t = CLAMP(sv[q] / (2.0f * wv[q]), real_t(0.0), real_t(1.0));
						dq *= t * t * (3.0f - 2.0f * t);
					}
					dep[q] = dq;
					const real_t gq = _ground(p2[q].x, p2[q].y, belt_r(q));
					const real_t tq = Math::is_finite(gq) ? gq - dq : (val.is_empty() ? real_t(result_min) : val[val.size() - 1]);
					val.push_back(tq);
					wt.push_back(1.0);
					len.push_back(1);
					while (val.size() > 1 && val[val.size() - 1] > val[val.size() - 2]) {
						const uint32_t u = val.size() - 2, v = val.size() - 1;
						val[u] = (val[u] * wt[u] + val[v] * wt[v]) / (wt[u] + wt[v]);
						wt[u] += wt[v];
						len[u] += len[v];
						val.resize(v);
						wt.resize(v);
						len.resize(v);
					}
				}
				for (uint32_t blk = 0, q = 0; blk < val.size(); blk++) {
					for (int t = 0; t < len[blk]; t++) {
						bed[q++] = val[blk];
					}
				}
				// Falling at least RIVER_MIN_SLOPE, and the mean-flow surface (0.6 of the depth over the bed) never rising.
				real_t stage_up = 1e30f;
				LocalVector<real_t> stv;
				stv.resize(cm);
				for (int q = 0; q < cm; q++) {
					if (q > 0) {
						bed[q] = MIN(bed[q], bed[q - 1] - RIVER_MIN_SLOPE * (sv[q] - sv[q - 1]));
					}
					stage_up = MIN(bed[q] + 0.6f * dep[q], stage_up - (q > 0 ? RIVER_MIN_SLOPE * (sv[q] - sv[q - 1]) : real_t(0.0)));
					real_t st = stage_up;
					if (end_level > -1e29f) {
						st = MAX(st, end_level);
					}
					stv[q] = st;
					const int c = cells[qcell[q]];
					if (water_body[c] == 0) {
						// A cell's stage is its own point's (on a densified reach the finer points between carry theirs
						// in river_course_stage): the least over every point standing for the cell put a steep reach's
						// water half a cell's fall under its banks, and one stage for all a cell's points a staircase.
						if (q % dense_sub == 0) {
							float &rs = river_stage[c];
							rs = Math::is_nan(rs) ? float(st) : MIN(rs, float(st));
						}
						river_cut_half[c] = MAX(river_cut_half[c], float(0.5f * wv[q]));
					}
				}
				if (dense_sub > 1) {
					for (int q = 0; (q + 1) * dense_sub < cm; q++) {
						const int c = cells[k + q];
						if (water_body[c] != 0 || river_course[c].size() != uint32_t(dense_sub - 1)) {
							continue;
						}
						LocalVector<float> &run = river_course_stage[c];
						run.resize(dense_sub - 1);
						for (int i = 1; i < dense_sub; i++) {
							run[i - 1] = float(stv[q * dense_sub + i]);
						}
					}
				}
				// Where the bed runs under the ground's bankfull top (through a bump), the banks lie back at no more than
				// gravel's angle of repose, 35 degrees (loose bank material stands at its repose; the ease's steepest
				// point is 1.5 times its mean): a slot cut a metre wide and metres deep read as a black canal.
				LocalVector<real_t> bankv;
				bankv.resize(cm);
				const real_t repose = real_t(1.5 / TerrainDMath::tan(Math::deg_to_rad(35.0)));
				for (int q = 0; q < cm; q++) {
					const real_t gq = _ground(p2[q].x, p2[q].y, belt_r(q));
					bankv[q] = Math::is_finite(gq) ? MAX(gq - (bed[q] + dep[q]), real_t(0.0)) * repose : real_t(0.0);
				}
				// How hard the course bends (Channel.bend): the cross-stream tilt of the bed in a bend, A h / R per unit of
				// depth across the half width (Engelund 1974; Johannesson and Parker 1989), with the scour factor A = 4
				// (Odgaard 1981: 2.5 to 6 in sand and gravel beds), so a = A (W / 2) / R. The radius is the circle's
				// through the course a bankfull width up and down from the point (a turn between two grid points of a
				// course snapped to the low line is not a bend a width or less across). Bars and pools in bends are an
				// alluvial bed's: pool-riffle reaches, under about 2 % (Montgomery and Buffington 1997, GSA Bulletin
				// 109); on plane-bed reaches (1-3 %) and steeper step-pool and cascade ones the bed is set by its coarse
				// load, so the tilt fades out between 1.5 % and 3 % of the bed's slope over ten widths.
				LocalVector<real_t> bendv;
				bendv.resize(cm);
				auto along = [&](real_t p_at) {
					const real_t at = CLAMP(p_at, real_t(0.0), sv[cm - 1]);
					int lo = 0, hi = cm - 1;
					while (hi - lo > 1) {
						const int mid = (lo + hi) / 2;
						(sv[mid] <= at ? lo : hi) = mid;
					}
					const real_t seg = sv[hi] - sv[lo];
					return p2[lo].lerp(p2[hi], seg > 1e-6f ? (at - sv[lo]) / seg : real_t(0.0));
				};
				for (int q = 0; q < cm; q++) {
					bendv[q] = 0.0;
					const real_t w = wv[q];
					if (sv[q] < w || sv[cm - 1] - sv[q] < w) {
						continue;
					}
					const Vector2 pa = along(sv[q] - w), pb = p2[q], pc = along(sv[q] + w);
					const Vector2 t1 = pb - pa, t2 = pc - pb;
					const real_t l = 0.5f * (t1.length() + t2.length());
					if (l < 1e-3f) {
						continue;
					}
					const real_t ang = Math::atan2(t1.x * t2.y - t1.y * t2.x, t1.dot(t2));
					// The bed's slope over ten widths.
					int q0 = q, q1 = q;
					while (q0 > 0 && sv[q] - sv[q0] < 5.0f * w) {
						q0--;
					}
					while (q1 < cm - 1 && sv[q1] - sv[q] < 5.0f * w) {
						q1++;
					}
					const real_t run = sv[q1] - sv[q0];
					const real_t slope = run > 1.0f ? MAX(bed[q0] - bed[q1], real_t(0.0)) / run : real_t(0.0);
					const real_t alluvial = 1.0f - real_t(Math::smoothstep(0.015, 0.03, double(slope)));
					bendv[q] = CLAMP(4.0f * 0.5f * w * ang / l, real_t(-1.0), real_t(1.0)) * alluvial;
				}
				// In pieces of 48 points (overlapping by one): each ground read near a channel walks all its points.
				for (int a = 0; a < cm - 1; a += 47) {
					const int b = MIN(a + 47, cm - 1);
					Channel ch;
					ch.half_width = 0.0;
					for (int q = a; q <= b; q++) {
						ch.points.push_back(p2[q]);
						ch.bed.push_back(bed[q]);
						ch.dep.push_back(dep[q]);
						ch.bank.push_back(bankv[q]);
						ch.bend.push_back(bendv[q]);
						ch.meander.push_back(meandv[q]);
						ch.belt_amp.push_back(ampv[q]);
						ch.belt_max = MAX(ch.belt_max, ampv[q]);
						ch.bank_max = MAX(ch.bank_max, bankv[q] * 2.0f);
						ch.half_width = MAX(ch.half_width, 0.5f * wv[q]);
					}
					ch.depth = dep[b];
					cut.push_back(std::move(ch));
				}
			}
			head = false;
			k = e + 1;
		}
	}
	for (Channel &ch : cut) {
		channels.push_back(std::move(ch));
	}
	_bucket_channels();
}

// The braidplains outwash_age made, for the water (a sheet over the plain at its stage: threads are wherever the bed
// dips below it, Peytavie et al. 2019) and for placement (no plants on the active gravel).
Array TerrainGenerator3D::get_braidplains() const {
	Array out;
	for (const Channel &ch : channels) {
		if (ch.braid.is_empty()) {
			continue;
		}
		PackedVector2Array line;
		PackedFloat32Array halves, stage;
		for (uint32_t k = 0; k < ch.points.size(); k++) {
			line.push_back(ch.points[k]);
			halves.push_back(ch.braid_half);
			stage.push_back(k < ch.stage.size() ? float(ch.stage[k]) : NAN);
		}
		Dictionary d;
		d["line"] = line; // centre line, world x z, downstream
		d["half_width"] = ch.braid_half;
		d["half_widths"] = halves; // per point
		d["stage"] = stage; // mean-flow water surface per point, world y, flat across, never rising downstream
		// m3/s at the head: the most any cell under the first tenth of the line carries (a lake cell there reads none).
		float q = ch.head_cell >= 0 ? _flow(ch.head_cell, river_month) : 0.0f;
		for (uint32_t k = 0; k <= ch.points.size() / 10; k++) {
			const int x = CLAMP(int(Math::round((ch.points[k].x - result_rect.position.x) / result_cell)), 0, nx - 1);
			const int z = CLAMP(int(Math::round((ch.points[k].y - result_rect.position.y) / result_cell)), 0, ny - 1);
			q = MAX(q, _flow(z * nx + x, river_month));
		}
		d["discharge"] = q;
		d["head_cell"] = ch.head_cell;
		// The river feeding it: the get_rivers() river whose points pass the head (within half_width) runs on through
		// the plain as its main thread and leaves it at the foot.
		d["head"] = line[0];
		d["foot"] = line[line.size() - 1];
		out.push_back(d);
	}
	return out;
}

Vector3 TerrainGenerator3D::_cell_position(int p_cell) const {
	const real_t x = result_rect.position.x + (p_cell % nx) * result_cell;
	const real_t z = result_rect.position.y + (p_cell / nx) * result_cell;
	return Vector3(x, 0.0, z);
}

// Sea cells: within coast_distance of an ocean edge, the coastline wandering by coast_roughness (fBm), or white in
// sea_map.
void TerrainGenerator3D::_build_sea_mask(LocalVector<uint8_t> &r_sea) const {
	const int n = nx * ny;
	r_sea.resize(n);
	memset(r_sea.ptr(), 0, n);
	const Rect2 &rect = result_rect;
	if (ocean_edges != 0) {
		const uint32_t s = uint32_t(seed) * 0x27D4EB2Fu + 0x165667B1u;
		const real_t w = (nx - 1) * cell_size;
		const real_t d = (ny - 1) * cell_size;
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				const real_t px = x * cell_size;
				const real_t pz = z * cell_size;
				// Soft minimum of the distances to the ocean edges (log-sum-exp), so corners are rounded.
				const double k = MAX(double(coast_distance) * 0.5, double(cell_size));
				double sum = 0.0;
				if (ocean_edges & OUTLET_NEGATIVE_X) {
					sum += TerrainDMath::exp(-px / k);
				}
				if (ocean_edges & OUTLET_POSITIVE_X) {
					sum += TerrainDMath::exp(-(w - px) / k);
				}
				if (ocean_edges & OUTLET_NEGATIVE_Z) {
					sum += TerrainDMath::exp(-pz / k);
				}
				if (ocean_edges & OUTLET_POSITIVE_Z) {
					sum += TerrainDMath::exp(-(d - pz) / k);
				}
				const double edge = sum > 0.0 ? -k * TerrainDMath::log(sum) : 1e30;
				const double wobble = TerrainErosionFilter::fbm(s, rect.position.x + px, rect.position.y + pz, coast_wavelength, 5);
				if (edge < coast_distance + coast_roughness * wobble) {
					r_sea[z * nx + x] = 1;
				}
			}
		}
	}
	// Coast guides: sea inside a closed line (outside with invert) or left of an open one.
	LocalVector<TerrainGuide3D *> guides;
	_guides(guides);
	// A drawn open coastline replaces the edges' own: its land side stays land out to the edge coast's reach
	// (coast_distance + coast_roughness, how far that line can wander in), so a headland drawn out to sea is not
	// flooded by the edge's sea. The sea sides of every guide are added after, so a closed bay drawn inside it stays.
	if (ocean_edges != 0) {
		const real_t reach = coast_distance + coast_roughness + cell_size;
		for (TerrainGuide3D *g : guides) {
			if (!g->is_enabled() || g->get_mode() != TerrainGuide3D::MODE_COAST || g->get_curve().is_null() || g->get_curve()->is_closed()) {
				continue;
			}
			const PackedVector3Array pts = g->get_global_points();
			if (pts.size() < 2 || Vector2(pts[0].x, pts[0].z).distance_to(Vector2(pts[pts.size() - 1].x, pts[pts.size() - 1].z)) < 1.0) {
				continue;
			}
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					const Vector2 q(rect.position.x + x * cell_size, rect.position.y + z * cell_size);
					if (r_sea[z * nx + x] && g->distance_to(q) < reach && !g->is_sea_at(q)) {
						r_sea[z * nx + x] = 0;
					}
				}
			}
		}
	}
	for (TerrainGuide3D *g : guides) {
		if (!g->is_enabled() || g->get_mode() != TerrainGuide3D::MODE_COAST) {
			continue;
		}
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				const Vector2 q(rect.position.x + x * cell_size, rect.position.y + z * cell_size);
				bool sea = g->is_sea_at(q);
				const real_t rough = g->get_roughness();
				if (rough > 0.0) {
					// The drawn line wanders by up to roughness either way (fBm, as the edge coasts' line does), so a
					// few clicks give a natural shore.
					const real_t d = g->distance_to(q);
					if (d < rough) {
						const uint32_t gs = uint32_t(seed) * 0x2C1B3C6Du + 0x297A2D39u;
						const double wob = TerrainErosionFilter::fbm(gs, q.x, q.y, MAX(4.0 * double(rough), 200.0), 5);
						sea = (sea ? double(d) : -double(d)) + double(rough) * wob > 0.0;
					}
				}
				if (sea) {
					r_sea[z * nx + x] = 1;
				}
			}
		}
	}
	if (sea_map.is_valid()) {
		Ref<Image> img = sea_map->get_image();
		if (img.is_valid() && !img->is_empty()) {
			img = img->duplicate();
			if (img->is_compressed()) {
				img->decompress();
			}
			img->convert(Image::FORMAT_RF);
			const int iw = img->get_width();
			const int ih = img->get_height();
			for (int z = 0; z < ny; z++) {
				for (int x = 0; x < nx; x++) {
					const int u = CLAMP(int(real_t(x) / MAX(nx - 1, 1) * iw), 0, iw - 1);
					const int v = CLAMP(int(real_t(z) / MAX(ny - 1, 1) * ih), 0, ih - 1);
					if (img->get_pixel(u, v).r > 0.5) {
						r_sea[z * nx + x] = 1;
					}
				}
			}
		}
	}
}

// Below the sea: the equilibrium shoreface profile of Bruun (1954) and Dean (1991), depth = A x^(2/3) at x metres
// offshore, then a shelf sloping on, with low fBm relief (bars and troughs) so it is not a perfect ramp. Above it:
// a beach of beach_slope over a width that varies along the coast, blended into the land behind; where the land is
// already lower than that (a flat valley mouth) it stays as it is.
static constexpr double PLUNGE_LAND = 30.0; // m inland the cliff's slope is carried down to the swash line
static constexpr double PLUNGE_SEA = 160.0; // m out to sea the plunging face and its foot reach
static constexpr double PLUNGE_DEPTH = 25.0; // m below the sea the face runs before the floor

void TerrainGenerator3D::_shape_coast(const LocalVector<uint8_t> &p_sea) {
	const int n = nx * ny;
	crest_baked.store(false, std::memory_order_release);
	crest_weight.clear();
	crest_rock.clear();
	std::vector<uint8_t> land(n);
	for (int i = 0; i < n; i++) {
		land[i] = p_sea[i] ? 0 : 1;
	}
	std::vector<double> to_land, to_sea;
	TerrainCoast::distance(nx, ny, cell_size, land.data(), to_land);
	TerrainCoast::distance(nx, ny, cell_size, p_sea.ptr(), to_sea);
	const double water = result_min;
	const double half = 0.5 * cell_size;
	const double surf = 300.0;
	beach.resize(n);
	memset(beach.ptr(), 0, sizeof(float) * n);
	const uint32_t s = uint32_t(seed) * 0x9E3779B1u + 0x7F4A7C15u;
	LocalVector<TerrainGuide3D *> guides, beach_guides;
	_guides(guides);
	for (TerrainGuide3D *g : guides) {
		if (g->is_enabled() && ((g->get_mode() == TerrainGuide3D::MODE_COAST && g->get_beach_width() >= 0.0) || (g->get_mode() == TerrainGuide3D::MODE_BEACH && g->get_beach_width() >= 0.0))) {
			beach_guides.push_back(g);
		}
	}
	auto beach_w = [&](double px, double pz) {
		double w = 0.0;
		if (beach_width > 0.0) {
			const double vary = CLAMP(0.5 + 0.5 * TerrainErosionFilter::fbm(s ^ 0x5bd1e995u, px, pz, MAX(double(coast_wavelength) * 0.5, 50.0), 3), 0.0, 1.0);
			const double t0 = CLAMP((vary - 0.3) / 0.4, 0.0, 1.0);
			w = 2.0 * beach_width * t0 * t0 * (3.0 - 2.0 * t0);
		}
		// Drawn beaches: a coast guide's own width along its line, a beach guide's within its band (blended over
		// the band's outer quarter), in tree order.
		for (const TerrainGuide3D *g : beach_guides) {
			const bool coast_g = g->get_mode() == TerrainGuide3D::MODE_COAST;
			const double reach = coast_g ? 2.0 * MAX(double(g->get_beach_width()), 0.0) + 120.0 + cell_size : double(g->get_width());
			const double d = g->distance_to(Vector2(px, pz));
			if (d >= reach) {
				continue;
			}
			const double tb = CLAMP((reach - d) / (0.25 * reach), 0.0, 1.0);
			w = Math::lerp(w, double(g->get_beach_width()), tb * tb * (3.0 - 2.0 * tb));
		}
		return w;
	};
	// Coastal plains: a guide's plain_width of low land inland of its beach at plain_height over the sea, rising 2 m a
	// km, so a foredune has a backshore to build on instead of banking against the hills. Measured strandplains (beach
	// ridge plains) lie 0.5 to 3.5 m above mean sea level, their ridges up to 5 m (Nooren et al. 2017, Earth Surf.
	// Dynam. 5, 529, the Usumacinta-Grijalva plain); a foredune needs a dry backshore above storm swash behind the beach
	// (Hesp 2002). x: width, y: height, blended over the guide's band as the beach width.
	auto plain_at = [&](double px, double pz) {
		Vector2 r;
		for (const TerrainGuide3D *g : beach_guides) {
			if (g->get_plain_width() <= 0.0) {
				continue;
			}
			const bool coast_g = g->get_mode() == TerrainGuide3D::MODE_COAST;
			const double reach = coast_g ? 2.0 * MAX(double(g->get_beach_width()), 0.0) + 2.0 * double(g->get_plain_width()) + 120.0 + cell_size : double(g->get_width());
			const double d = g->distance_to(Vector2(px, pz));
			if (d >= reach) {
				continue;
			}
			const double tb = CLAMP((reach - d) / (0.25 * reach), 0.0, 1.0);
			const double k = tb * tb * (3.0 - 2.0 * tb);
			r.x = Math::lerp(r.x, real_t(g->get_plain_width()), real_t(k));
			r.y = r.y > 0.0f ? Math::lerp(r.y, real_t(g->get_plain_height()), real_t(k)) : real_t(g->get_plain_height());
		}
		return r;
	};
	// Plunging cliffs (Sunamura 1992, Geomorphology of Rocky Coasts; Trenhaile 1987): where steep rock meets deep
	// water the waves reflect off the face instead of breaking, cut no platform, and the cliff runs on below the sea
	// (a drowned steep coast, as the Holocene rise left many). The run grades every coast to a beach-like foot: a
	// strip a metre over the swash and a seabed a metre or two deep for tens of metres, so no cliff ever reached the
	// water. Here the land's slope 15 to 80 m in from the sea (its mean over some 40 m along the coast) is carried
	// down through that strip and on below the sea, to PLUNGE_DEPTH, where it is steeper than about 31 degrees
	// (full past 40), save in coves that keep a pocket beach; the beach goes there and the seabed joins the Dean
	// profile further out.
	std::vector<float> plunge(n, 0.0f), plunge_slope(n, 0.0f);
	if (plunging_cliffs) {
		std::vector<double> num(n, 0.0), den(n, 0.0), tmpd(n, 0.0);
		for (int i = 0; i < n; i++) {
			if (p_sea[i] || to_sea[i] > 80.0 || to_sea[i] < 15.0) {
				continue;
			}
			const int x = i % nx, z = i / nx;
			double g = 0.0;
			if (x > 0 && x < nx - 1 && z > 0 && z < ny - 1) {
				const double gx = (heights[i + 1] - heights[i - 1]) / (2.0 * cell_size);
				const double gz = (heights[i + nx] - heights[i - nx]) / (2.0 * cell_size);
				g = Math::sqrt(gx * gx + gz * gz);
			}
			num[i] = g;
			den[i] = 1.0;
		}
		const int rad = MAX(int(Math::ceil(20.0 / cell_size)), 1);
		auto blur = [&](std::vector<double> &v) {
			for (int axis = 0; axis < 2; axis++) {
				for (int z = 0; z < ny; z++) {
					for (int x = 0; x < nx; x++) {
						double acc = 0.0;
						for (int d = -rad; d <= rad; d++) {
							const int xx = axis == 0 ? x + d : x, zz = axis == 1 ? z + d : z;
							if (xx >= 0 && zz >= 0 && xx < nx && zz < ny) {
								acc += v[zz * nx + xx];
							}
						}
						tmpd[z * nx + x] = acc;
					}
				}
				v.swap(tmpd);
			}
		};
		blur(num);
		blur(den);
		for (int i = 0; i < n; i++) {
			if (den[i] > 0.5) {
				const double sl = num[i] / den[i];
				plunge_slope[i] = float(MIN(sl, 1.5));
				// Most steep stretches plunge; some keep a pocket beach in a cove (a low noise along the coast).
				const double px = result_rect.position.x + (i % nx) * cell_size, pz = result_rect.position.y + (i / nx) * cell_size;
				const double cove = 0.5 + 0.5 * TerrainErosionFilter::fbm(s ^ 0x2545F491u, px, pz, 350.0, 2);
				plunge[i] = float(Math::smoothstep(0.6, 0.84, sl) * Math::smoothstep(0.3, 0.45, cove));
			}
		}
		// Out to sea (and down to the swash line) from the nearest coast that has a value: grown a cell a pass.
		const int passes = int(Math::ceil(PLUNGE_SEA / cell_size)) + 2;
		for (int pass = 0; pass < passes; pass++) {
			bool grew = false;
			std::vector<float> np = plunge, ns = plunge_slope;
			for (int i = 0; i < n; i++) {
				if (den[i] > 0.5 || plunge[i] > 0.0f) {
					continue;
				}
				const int x = i % nx, z = i / nx;
				float best = 0.0f, bs = 0.0f;
				const int nb[4] = { x > 0 ? i - 1 : -1, x < nx - 1 ? i + 1 : -1, z > 0 ? i - nx : -1, z < ny - 1 ? i + nx : -1 };
				for (int k = 0; k < 4; k++) {
					if (nb[k] >= 0 && plunge[nb[k]] > best) {
						best = plunge[nb[k]];
						bs = plunge_slope[nb[k]];
					}
				}
				if (best > 0.0f) {
					np[i] = best;
					ns[i] = bs;
					grew = true;
				}
			}
			plunge.swap(np);
			plunge_slope.swap(ns);
			if (!grew) {
				break;
			}
		}
	}
	for (int i = 0; i < n; i++) {
		const double px = result_rect.position.x + (i % nx) * cell_size;
		const double pz = result_rect.position.y + (i / nx) * cell_size;
		if (p_sea[i]) {
			const double x = to_land[i] < 1e29 ? MAX(to_land[i] - half, 0.25 * cell_size) : 1e9;
			double depth = seabed_profile * TerrainDMath::pow(x, 2.0 / 3.0) + shelf_slope * MAX(x - surf, 0.0);
			depth *= 1.0 + 0.2 * TerrainErosionFilter::fbm(s, px, pz, 400.0, 3);
			const double pl = plunge[i] > 0.0f && plain_at(px, pz).x <= 0.0f ? double(plunge[i]) * (1.0 - CLAMP(beach_w(px, pz) * (1.0 - Math::smoothstep(0.0, 0.5, double(plunge[i]))) / 10.0, 0.0, 1.0)) : 0.0;
			if (pl > 0.0 && x < PLUNGE_SEA) {
				// The face goes on below the water to PLUNGE_DEPTH, then the floor eases into the profile by PLUNGE_SEA.
				const double face = MIN(double(plunge_slope[i]) * x, PLUNGE_DEPTH);
				const double fade = 1.0 - Math::smoothstep(0.5 * PLUNGE_SEA, PLUNGE_SEA, x);
				depth = MAX(depth, pl * fade * face);
			}
			heights[i] = float(water - CLAMP(depth, 0.1, double(max_sea_depth)));
		} else if (to_sea[i] < 1e29) {
			const double x = MAX(to_sea[i] - half, 0.0);
			// Land never lies at sea level: a coastal plain the run graded flat to the sea (its outlets) is lifted to a
			// beach rising at beach_slope over beach_width, then 2 m per km inland, so it stays dry above the swash.
			const double floor_h = water + 0.15 + beach_slope * MIN(x, double(beach_width)) + 0.002 * MAX(x - double(beach_width), 0.0);
			heights[i] = float(MAX(double(heights[i]), floor_h));
			const Vector2 plain = plain_at(px, pz);
			if (plain.x > 0.0f) {
				// The plain: from the beach face's top at the guide's beach width out to plain_width, then the land it cut
				// back into, an old sea cliff degraded to a bluff: no steeper than 35 degrees (abandoned cliffs relax to
				// their debris' angle of repose; the blend's steepest point is 1.5 times its mean), and over at least a
				// third of the plain's width.
				const double bw = MAX(beach_w(px, pz), 0.0);
				const double edge = bw + double(plain.x);
				const double rel = MAX(double(heights[i]) - water - double(plain.y), 0.0);
				const double back = MAX(MAX(double(plain.x) / 3.0, 60.0), 1.5 * rel / TerrainDMath::tan(Math::deg_to_rad(35.0)));
				if (x < edge + back) {
					const double top = water + MAX(double(plain.y), beach_slope * bw + 0.15);
					const double rise = Math::smoothstep(0.0, MAX(bw, 1.0), x); // the berm to the plain over the beach
					const double ph = Math::lerp(water + MAX(beach_slope * x, 0.15), top, rise) + 0.002 * MAX(x - bw, 0.0);
					const double t = CLAMP((x - edge) / back, 0.0, 1.0);
					const double blend = t * t * (3.0 - 2.0 * t);
					heights[i] = float(MIN(double(heights[i]), Math::lerp(ph, double(heights[i]), blend)));
				}
			}
			// Beaches along some stretches of the coast and none along others (cliffs), from low noise: a beach
			// face of beach_slope up to w from the waterline, then a backshore blending into the land over 60 m.
			// A plunging stretch has no beach: the waves reflect off the face and carry the sand away.
			// A coastal plain is no cliff: no plunge there.
			const double pk = plain.x > 0.0f ? 0.0 : double(plunge[i]);
			const double w = beach_w(px, pz) * (1.0 - Math::smoothstep(0.0, 0.5, pk));
			// Plunging cliffs: the cliff's slope carried down to the water (no strip at the swash line).
			const double pl = pk * (1.0 - CLAMP(w / 10.0, 0.0, 1.0));
			if (pl > 0.0 && x < PLUNGE_LAND) {
				heights[i] = float(MAX(double(heights[i]), water + 0.15 + pl * double(plunge_slope[i]) * x));
			}
			if (w <= 0.0) {
				continue;
			}
			const double back = 60.0;
			if (w > 0.0 && x < w + back) {
				const double t = CLAMP((x - w) / back, 0.0, 1.0);
				const double blend = t * t * (3.0 - 2.0 * t);
				const double beach_h = water + MAX(beach_slope * x, 0.15);
				heights[i] = float(MIN(double(heights[i]), Math::lerp(beach_h, double(heights[i]), blend)));
				// Sand only on the backshore that stays low: where the land behind rises well over the beach face
				// (a valley floor or cliff foot inland, the blend keeping it tens of metres up) it is that land's ground,
				// not beach. Storm swash and wind lift sand a few metres over the berm (backshore and foredune), not 15
				// (a beige sand floor drew at a snowy cliff foot 15 m up, 60 m inland).
				const double over = double(heights[i]) - beach_h;
				beach[i] = float((1.0 - blend) * (1.0 - Math::smoothstep(2.0, 6.0, over)));
			}
		}
	}
	_coast_exposure(p_sea, to_sea.data());
}

// Wave exposure along the coast from the fetch (the open water a wind blows over towards a point, the classic
// measure of exposure: Burrows et al. 2008, "Wave exposure indices from digital coastlines"; Keddy 1982). From every
// cell within COAST_EXPOSURE_REACH of the sea, 32 rays: each crosses up to that reach of land to the water, then counts
// the open water until land again, out to FETCH_MAX (or the grid's edge, the open ocean beyond it). Exposure is the mean
// over the rays of log(1 + fetch / 100 m) against the same for FETCH_MAX: 0 in an enclosed inlet, about 0.5 behind a
// headland or in a bay a few hundred metres across, 1 on a coast open to the ocean. Salt marsh grows only on the
// sheltered end; shingle and strandlines on exposed backshores.
static constexpr double COAST_EXPOSURE_REACH = 300.0;
static constexpr double FETCH_MAX = 5000.0;

struct CoastExposureJob {
	const TerrainGenerator3D *gen = nullptr;
	const uint8_t *sea = nullptr;
	const int *cells = nullptr;
	float *out = nullptr;
};

void TerrainGenerator3D::_coast_exposure_task(void *p_userdata, uint32_t p_index) {
	const CoastExposureJob *job = static_cast<const CoastExposureJob *>(p_userdata);
	const int i = job->cells[p_index];
	job->out[i] = job->gen->_coast_exposure_cell(job->sea, i);
}

float TerrainGenerator3D::_coast_exposure_cell(const uint8_t *p_sea, int p_i) const {
	constexpr int DIRS = 32;
	const double step = 0.5 * cell_size;
	const double norm = TerrainDMath::log(1.0 + FETCH_MAX / 100.0);
	const double x0 = (p_i % nx) * cell_size, z0 = (p_i / nx) * cell_size;
	double sum = 0.0;
	for (int d = 0; d < DIRS; d++) {
		const double a = (d + 0.5) * Math::TAU / DIRS;
		const double dx = TerrainDMath::cos(a) * step, dz = TerrainDMath::sin(a) * step;
		double t = 0.0, fetch = 0.0;
		bool wet = false;
		double x = x0, z = z0;
		while (true) {
			x += dx;
			z += dz;
			t += step;
			const int ix = int(Math::round(x / cell_size)), iz = int(Math::round(z / cell_size));
			if (ix < 0 || iz < 0 || ix >= nx || iz >= ny) {
				fetch = wet ? FETCH_MAX : 0.0; // off the grid: open ocean once at sea, unknown land otherwise
				break;
			}
			if (p_sea[iz * nx + ix]) {
				wet = true;
				fetch += step;
				if (fetch >= FETCH_MAX) {
					break;
				}
			} else if (wet || t > COAST_EXPOSURE_REACH) {
				break; // land again, or too far inland to see the sea this way
			}
		}
		sum += TerrainDMath::log(1.0 + MIN(fetch, FETCH_MAX) / 100.0) / norm;
	}
	return float(sum / DIRS);
}

void TerrainGenerator3D::_coast_exposure(const LocalVector<uint8_t> &p_sea, const double *p_to_sea) {
	const int n = nx * ny;
	coast_exposure.resize(n);
	memset(coast_exposure.ptr(), 0, sizeof(float) * n);
	// Land cells near the sea (vegetation asks on land; the shoreline cell is land).
	LocalVector<int> cells;
	for (int i = 0; i < n; i++) {
		if (!p_sea[i] && p_to_sea[i] < COAST_EXPOSURE_REACH) {
			cells.push_back(i);
		}
	}
	if (cells.is_empty()) {
		return;
	}
	CoastExposureJob job;
	job.gen = this;
	job.sea = p_sea.ptr();
	job.cells = cells.ptr();
	job.out = coast_exposure.ptr();
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&TerrainGenerator3D::_coast_exposure_task, &job, int(cells.size()), -1, true, SNAME("TerrainGenerator3D coast exposure"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
}

real_t TerrainGenerator3D::get_beach_at(const Vector3 &p_global_position) const {
	if (beach.size() != heights.size()) {
		return 0.0;
	}
	const float v = _sample(beach, p_global_position.x, p_global_position.z);
	return Math::is_nan(v) ? 0.0 : CLAMP(v, 0.0f, 1.0f);
}

real_t TerrainGenerator3D::get_coast_exposure_at(const Vector3 &p_global_position) const {
	if (coast_exposure.size() != heights.size()) {
		return 0.0;
	}
	const float v = _sample(coast_exposure, p_global_position.x, p_global_position.z);
	return Math::is_nan(v) ? 0.0 : CLAMP(v, 0.0f, 1.0f);
}

// A marker's downstream dam face: "face_slope" metadata (rise over run), or "rock_lip" for a bedrock sill (a steep
// face of 3, about 72 degrees) that holds a lake right above a waterfall without burying the fall under a debris
// apron, as the default landslide-dam face (0.35) does on a steep reach. -1: the default.
double TerrainGenerator3D::_marker_face_slope(const Node3D *p_marker) {
	if (p_marker->has_meta("face_slope")) {
		return MAX(double(p_marker->get_meta("face_slope")), 0.05);
	}
	if (p_marker->has_meta("rock_lip") && bool(p_marker->get_meta("rock_lip"))) {
		return 3.0;
	}
	return -1.0;
}

// Lakes: the dams on lake markers first, then automatic ones on valley floors with at least lake_catchment above
// them, in a seeded order, lake_spacing apart, away from the sea.
/* Fall lips */

// A free-falling fall needs a face the jet clears: over hard rock the face stands vertical (the caprock lip). The
// grid holds a drop over a whole cell at best (16 m: about 58 degrees for 25 m), so each fall the rivers make over
// hard rock (at least 4 m, rock at the lip at least half hard) is kept here, and _ground holds the lip's height to the
// middle of the drop and the foot's after it, the step taking LIP_FACE metres.
void TerrainGenerator3D::_bake_lips(bool p_same_rivers) {
	// The near sky and sun windows read the ground (lips, pools and gorges included) on worker threads: a read of a
	// bucket while the lists were cleared indexed an empty gorge list (issue #433).
	_wait_ground_readers();
	lip_bx = lip_bz = 0;
	lips.clear();
	pools.clear();
	gorges.clear();
	lip_buckets.clear();
	const bool hard_map = hardness.size() == uint32_t(nx * ny);
	const bool sills = sill_cells.size() == uint32_t(nx * ny);
	const bool want_lips = fall_lips && (hard_map || sills);
	if (!want_lips && !plunge_pools) {
		return;
	}
	// The rivers' cells and widths follow the water alone: kept from the last call while it is unchanged.
	if (!p_same_rivers || lips_rivers.is_empty()) {
		lips_rivers = _rivers(1.0e5, true);
	}
	const Array rivers = lips_rivers;
	for (int r = 0; r < rivers.size(); r++) {
		const Dictionary d = rivers[r];
		const PackedInt32Array cells = d["cells"];
		const PackedFloat32Array widths = d["widths"];
		auto steep = [&](int a) {
			const int u = cells[a], v = cells[a + 1];
			const real_t run = result_cell * Math::sqrt(real_t((u % nx - v % nx) * (u % nx - v % nx) + (u / nx - v / nx) * (u / nx - v / nx)));
			return heights[u] - heights[v] > run;
		};
		int k = 0;
		while (k + 1 < cells.size()) {
			if (!steep(k)) {
				k++;
				continue;
			}
			int e = k;
			while (e + 1 < cells.size() && steep(e)) {
				e++;
			}
			const int u = cells[k], v = cells[e];
			const real_t drop = heights[u] - heights[v];
			if (drop < 4.0f) {
				k = e;
				continue;
			}
			const Vector3 a = _cell_position(u), b = _cell_position(v);
			const Vector2 origin = Vector2(a.x, a.z);
			Vector2 top = origin;
			Vector2 dv = Vector2(b.x, b.z) - top;
			real_t run = dv.length();
			Vector2 dir = run > 0.0 ? dv / run : Vector2(0, 1);
			real_t h_top = heights[u], h_foot = heights[v];
			const real_t width = MAX(real_t(widths[k]), real_t(4.0));
			const bool massive = sills && sill_cells[u] > 0.5f;
			const bool lipped = want_lips && ((hard_map && hardness[u] >= 0.5f) || massive);
			// Gorge: the lip has worn back upstream for gorge_age years at gorge_rate sqrt(Q) metres a year (knickpoint
			// celerity, Crosby and Whipple 2006; the rate fitted to Niagara, Gilbert 1907), a twentieth of that in
			// massive rock (a riegel; Lamb and Dietrich 2009). It stops short of a lake (the fall would drain it) and
			// of the fall above, and leaves a slot as wide as the river with a floor falling gently to the old foot.
			if (lipped && gorge_age > 0.0) {
				const real_t q = MAX(real_t(_flow(u, river_month)), real_t(0.0));
				real_t want = real_t(gorge_age) * real_t(gorge_rate) * Math::sqrt(q) * (massive ? 0.05f : 1.0f);
				Gorge g;
				g.half_width = MAX(0.5f * width + 1.0f, real_t(3.0));
				g.points.push_back(Vector2(b.x, b.z));
				g.points.push_back(origin);
				real_t len = 0.0;
				int j = k;
				Vector2 lip_at = origin;
				while (j > 0 && want > 0.0) {
					const int c = cells[j - 1];
					if ((water_body.size() == uint32_t(nx * ny) && water_body[c] != 0) || (lake_rim.size() == uint32_t(nx * ny) && !Math::is_nan(lake_rim[c])) || (j - 1 > 0 && steep(j - 2))) {
						break;
					}
					if (c % nx < 3 || c / nx < 3 || c % nx >= nx - 3 || c / nx >= ny - 3) {
						break; // the river came in over the map's edge: its reach above is not here
					}
					const Vector3 cp = _cell_position(c);
					const Vector2 p2(cp.x, cp.z);
					const real_t step = p2.distance_to(lip_at);
					// Keep two cells of the reach above the new lip untouched.
					if (j - 1 < 2) {
						break;
					}
					if (step >= want) {
						lip_at = lip_at + (p2 - lip_at) * (want / MAX(step, real_t(1e-3)));
						h_top = Math::lerp(h_top, real_t(heights[c]), want / MAX(step, real_t(1e-3)));
						len += want;
						want = 0.0;
						g.points.push_back(lip_at);
						break;
					}
					lip_at = p2;
					h_top = heights[c];
					len += step;
					want -= step;
					g.points.push_back(lip_at);
					j--;
				}
				if (len >= 2.0f) {
					g.points.reverse(); // new lip first, down to the old foot
					g.floor_top = h_foot + 0.01f * len;
					g.floor_bottom = h_foot;
					real_t total = 0.0;
					for (uint32_t i = 1; i < g.points.size(); i++) {
						total += g.points[i].distance_to(g.points[i - 1]);
					}
					g.length = total;
					g.origin = origin;
					// The new fall: from the worn-back lip into the head of the slot.
					dir = (g.points[1] - g.points[0]).normalized();
					top = g.points[0] - dir * (0.5f * LIP_FACE + 1.0f);
					run = LIP_FACE + 2.0f;
					h_foot = g.floor_top;
					gorges.push_back(g);
				}
			}
			if (lipped) {
				FallLip lip;
				lip.origin = origin;
				lip.top = top;
				lip.run = run;
				lip.dir = dir;
				lip.h_top = h_top;
				lip.h_bottom = h_foot;
				lip.half_width = width;
				// Tall falls (a hanging valley's lip, a bar face) do not get a built step: the face is already there
				// and the water runs over it. The river only notches the lip, the notch narrowing and shallowing down
				// the face (Yosemite, Staubbach, the falls off riegels: a cleft at the brink, the wall sheer below,
				// rockfall at the foot; Crosby and Whipple 2006, Lamb et al. 2007).
				lip.notch = h_top - h_foot > NOTCH_DROP;
				lips.push_back(lip);
			}
			// The pool where the jet lands: past the face (the lip's step sits mid-run), or at the foot of a fall that
			// runs down its rock. None where the fall ends in a lake or the sea.
			const bool wet = water_body.size() == uint32_t(nx * ny) && water_body[v] != 0;
			if (plunge_pools && !wet) {
				const real_t q = MAX(real_t(_flow(u, river_month)) / real_t(widths[k] > 0.5f ? widths[k] : 0.5f), real_t(1e-4));
				const real_t v0 = TerrainDMath::pow(9.81f * q, real_t(1.0 / 3.0));
				const real_t throw_m = v0 * Math::sqrt(2.0f * MAX(h_top - h_foot, real_t(0.0)) / 9.81f);
				const bool stepped = lipped && !(h_top - h_foot > NOTCH_DROP);
				const real_t face_at = stepped ? 0.5f * run - 0.5f * LIP_FACE : 0.0f;
				const real_t face_end = stepped ? 0.5f * run + 0.5f * LIP_FACE : run;
				// Mason and Arumugam 1985: D + Y = 3.27 q^0.60 H^0.05 h^0.15 / (g^0.30 d^0.10); tailwater h at the
				// critical depth, cobbles d = 0.3 m. At least 1.5 m (a fall of 4 m or more always leaves a hollow).
				const real_t h = MAX(TerrainDMath::pow(q * q / 9.81f, real_t(1.0 / 3.0)), real_t(0.2));
				const real_t dy = 3.27f * TerrainDMath::pow(q, real_t(0.60)) * TerrainDMath::pow(MAX(h_top - h_foot, real_t(1.0)), real_t(0.05)) * TerrainDMath::pow(h, real_t(0.15)) / (TerrainDMath::pow(real_t(9.81), real_t(0.30)) * TerrainDMath::pow(real_t(0.3), real_t(0.10)));
				PlungePool pool;
				pool.top = origin;
				pool.depth = CLAMP(dy - h, real_t(1.5), real_t(15.0));
				// Pagliara et al. 2006: the scour hole is several times longer than deep; and wider than the jet.
				pool.radius = MAX(MAX(0.35f * width, 3.0f * pool.depth), real_t(4.0));
				const real_t s = MAX(face_at + throw_m, face_end + 0.5f * pool.radius);
				pool.center = top + dir * s;
				// The floor hangs from the ground where the pool lies (past the foot cell the bed may keep falling). A pool
				// centred past the world's edge hangs from the ground at that edge: there is none past it, and the part of
				// the pool inside the world was a hole without a height.
				const Vector2 bed = pool.center.clamp(result_rect.position, result_rect.get_end());
				pool.foot = MIN(h_foot, _sample(heights, bed.x, bed.y));
				pool.dir = dir;
				pools.push_back(pool);
			}
			k = e;
		}
	}
	if (lips.is_empty() && pools.is_empty() && gorges.is_empty()) {
		return;
	}
	lip_bx = int(Math::ceil(result_rect.size.x / LIP_BUCKET)) + 1;
	lip_bz = int(Math::ceil(result_rect.size.y / LIP_BUCKET)) + 1;
	lip_buckets.resize(lip_bx * lip_bz);
	auto add = [&](const Vector2 &p_c, real_t p_reach, int p_index) {
		const int x0 = CLAMP(int(Math::floor((p_c.x - p_reach - result_rect.position.x) / LIP_BUCKET)), 0, lip_bx - 1);
		const int x1 = CLAMP(int(Math::floor((p_c.x + p_reach - result_rect.position.x) / LIP_BUCKET)), 0, lip_bx - 1);
		const int z0 = CLAMP(int(Math::floor((p_c.y - p_reach - result_rect.position.y) / LIP_BUCKET)), 0, lip_bz - 1);
		const int z1 = CLAMP(int(Math::floor((p_c.y + p_reach - result_rect.position.y) / LIP_BUCKET)), 0, lip_bz - 1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				lip_buckets[z * lip_bx + x].push_back(p_index);
			}
		}
	};
	// Lips by index, pools after them (index lips.size() + j).
	for (uint32_t i = 0; i < lips.size(); i++) {
		const FallLip &l = lips[i];
		add(l.top, l.half_width + LIP_SIDE + l.run + LIP_END, int(i));
	}
	for (uint32_t j = 0; j < pools.size(); j++) {
		add(pools[j].center, pools[j].radius * POOL_BAR, int(lips.size() + j));
	}
	// Gorges after the pools, one entry per segment's bucket span.
	for (uint32_t j = 0; j < gorges.size(); j++) {
		const Gorge &g = gorges[j];
		for (uint32_t i = 1; i < g.points.size(); i++) {
			add((g.points[i] + g.points[i - 1]) * 0.5f, 0.5f * g.points[i].distance_to(g.points[i - 1]) + g.half_width + GORGE_WALL, int(lips.size() + pools.size() + j));
		}
	}
}

float TerrainGenerator3D::_apply_lips(real_t p_x, real_t p_z, float p_g) const {
	const int bx = int(Math::floor((p_x - result_rect.position.x) / LIP_BUCKET));
	const int bz = int(Math::floor((p_z - result_rect.position.y) / LIP_BUCKET));
	if (bx < 0 || bz < 0 || bx >= lip_bx || bz >= lip_bz) {
		return p_g;
	}
	float g = p_g;
	const LocalVector<int> &bucket = lip_buckets[bz * lip_bx + bx];
	int last_gorge = -1;
	for (int i : bucket) {
		const int gi = i - int(lips.size() + pools.size());
		if (gi < 0 || gi >= int(gorges.size()) || gi == last_gorge) {
			continue;
		}
		last_gorge = gi;
		// The slot: within the half width the floor (falling gently from the new lip to the old foot), walls standing
		// over GORGE_WALL metres beside it.
		const Gorge &gg = gorges[gi];
		const Vector2 pp(p_x, p_z);
		real_t best = 1e30f, at = 0.0, acc = 0.0;
		for (uint32_t k = 1; k < gg.points.size(); k++) {
			const Vector2 a = gg.points[k - 1], b = gg.points[k];
			const Vector2 ab = b - a;
			const real_t l2 = MAX(ab.length_squared(), real_t(1e-6));
			const real_t t = CLAMP((pp - a).dot(ab) / l2, real_t(0.0), real_t(1.0));
			const real_t dd = pp.distance_to(a + ab * t);
			if (dd < best) {
				best = dd;
				at = acc + t * Math::sqrt(l2);
			}
			acc += Math::sqrt(l2);
		}
		if (best >= gg.half_width + GORGE_WALL) {
			continue;
		}
		const real_t floor_h = Math::lerp(gg.floor_top, gg.floor_bottom, CLAMP(at / MAX(gg.length, real_t(1e-3)), real_t(0.0), real_t(1.0)));
		const real_t w = best <= gg.half_width ? 1.0 : 1.0 - (best - gg.half_width) / GORGE_WALL;
		if (g > floor_h) {
			g = float(Math::lerp(real_t(g), floor_h, real_t(w * w * (3.0 - 2.0 * w))));
		}
	}
	for (int i : bucket) {
		if (i >= int(lips.size())) {
			continue;
		}
		const FallLip &l = lips[i];
		const Vector2 q = Vector2(p_x, p_z) - l.top;
		const real_t s = q.dot(l.dir);
		const real_t t = Math::abs(q.cross(l.dir));
		if (s < -LIP_END || s > l.run + LIP_END || t > l.half_width + LIP_SIDE) {
			continue;
		}
		auto fade = [](real_t x) { return x * x * (real_t(3.0) - real_t(2.0) * x); };
		if (l.notch) {
			// The notch: up to 0.4 of the river's width deep (2 to 10 m) from 6 m below the brink, fading out down the
			// face (gone by a third of the run), a rounded V that narrows as it goes
			// down, its walls wandering by a quarter of its width (jointed rock, not a saw cut).
			// The brink itself keeps its height: the river and its lake are graded to it (a notch through the lip would
			// drain the lake and leave the water above the rock), so the cleft opens just over the edge.
			if (s <= 0.0 || s > l.run) {
				continue;
			}
			const real_t sa = s / MAX(l.run, real_t(1.0));
			const real_t depth_at = CLAMP(0.4f * l.half_width, real_t(2.0), real_t(10.0)) * fade(CLAMP(s / 6.0, 0.0, 1.0)) * fade(CLAMP(1.0 - 3.0 * sa, 0.0, 1.0));
			if (depth_at <= 0.0) {
				continue;
			}
			const uint32_t ns = uint32_t(seed) * 0x9E3779B1u + uint32_t(i) * 7919u;
			const real_t hw = MAX(0.6f * l.half_width, real_t(3.0)) * (1.0f - 0.5f * CLAMP(sa * 3.0, 0.0, 1.0)) * (1.0f + 0.25f * TerrainErosionFilter::fbm(ns, s, 13.0, 6.0, 3));
			const real_t side = (q.cross(l.dir) > 0.0 ? 1.0 : -1.0);
			const real_t x = (t + 0.15f * hw * TerrainErosionFilter::fbm(ns + 1u, s, side * 29.0, 4.0, 2)) / MAX(hw, real_t(1.0));
			if (x >= 1.0) {
				continue;
			}
			const real_t prof = fade(1.0 - x) * (1.0 - 0.3 * x); // flat-ish bed, walls steepening outwards
			g = float(real_t(g) - depth_at * prof);
			continue;
		}
		const real_t wa = s < 0.0 ? fade(CLAMP(1.0 + s / LIP_END, 0.0, 1.0)) : (s > l.run ? fade(CLAMP(1.0 - (s - l.run) / LIP_END, 0.0, 1.0)) : 1.0);
		const real_t wl = t <= l.half_width ? 1.0 : fade(CLAMP(1.0 - (t - l.half_width) / LIP_SIDE, 0.0, 1.0));
		const real_t w = wa * wl;
		if (w <= 0.0) {
			continue;
		}
		// The step: the lip's height to the middle of the drop, the foot's after it. The face line wanders by up
		// to 2 m along its length (jointed rock breaks off in blocks, not along a ruler).
		const Vector2 along = Vector2(-l.dir.y, l.dir.x);
		const real_t wander = 2.0 * TerrainErosionFilter::fbm(uint32_t(seed) * 0x9E3779B1u + uint32_t(i), q.dot(along), real_t(i) * 97.0, 9.0, 3);
		const real_t u = CLAMP((s - 0.5 * l.run - wander) / LIP_FACE + 0.5, 0.0, 1.0);
		const real_t h = Math::lerp(l.h_top, l.h_bottom, fade(u));
		g = float(Math::lerp(real_t(g), h, w));
	}
	// Pools after the lips: a bowl (1 - (r/R)^2)^2 deep at the centre, flat at the rim, cut below the foot.
	for (int i : bucket) {
		if (i < int(lips.size()) || i >= int(lips.size() + pools.size())) {
			continue;
		}
		const PlungePool &pl = pools[i - lips.size()];
		const Vector2 d = Vector2(p_x, p_z) - pl.center;
		const real_t r2 = d.length_squared() / (pl.radius * pl.radius);
		if (r2 >= POOL_BAR * POOL_BAR) {
			continue;
		}
		// The tail bar: what the jet scours out piles up downstream of the hole (Pagliara et al. 2006), so the pool
		// holds water where the ground falls away below the foot. Up to the foot's height, peaking just past the
		// rim, on the downstream side only, and at most the depth plus a metre high.
		const real_t r = Math::sqrt(r2);
		const real_t ahead = d.dot(pl.dir) / MAX(d.length(), real_t(1e-3));
		if (ahead > 0.0 && r > 0.8) {
			const real_t x = (r - 0.8) / (POOL_BAR - 0.8);
			const real_t bump = TerrainDMath::sin(Math::PI * x);
			const real_t raise = CLAMP(pl.foot - real_t(g), real_t(0.0), pl.depth + 1.0f);
			g += float(raise * bump * Math::sqrt(ahead));
		}
		if (r2 >= 1.0) {
			continue;
		}
		const real_t floor_h = pl.foot - pl.depth * (1.0 - r2) * (1.0 - r2);
		g = MIN(g, float(floor_h));
	}
	return g;
}

/* Inflows */

LocalVector<TerrainGenerator3D::InflowPoint> TerrainGenerator3D::_inflow_points() const {
	LocalVector<InflowPoint> pts;
	for (const InflowPoint &ip : nest_inflows) {
		pts.push_back(ip); // a nest: the parent's rivers entering over its edges
	}
	for (int m = 0; m < inflows.size(); m++) {
		const Node3D *marker = Object::cast_to<Node3D>(get_node_or_null(inflows[m]));
		if (!marker) {
			WARN_PRINT(vformat("TerrainGenerator3D: inflow marker %s is not a Node3D in the tree; ignored.", String(inflows[m])));
			continue;
		}
		InflowPoint ip;
		const Vector3 p = marker->get_global_position();
		ip.position = Vector2(p.x, p.z);
		// A marker with only a sill (no area metadata and a sill or level) brings no land in.
		const bool sill_only = !marker->has_meta("area") && (marker->has_meta("sill") || marker->has_meta("level"));
		ip.area = sill_only ? 0.0 : double(marker->has_meta("area") ? real_t(marker->get_meta("area")) : inflow_area) * 1.0e6;
		ip.sill = marker->has_meta("sill") ? double(real_t(marker->get_meta("sill"))) : 0.0;
		ip.erosion = marker->has_meta("erosion") ? CLAMP(double(real_t(marker->get_meta("erosion"))), 0.0, 1.0) : 1.0;
		if (marker->has_meta("level")) {
			ip.level = double(real_t(marker->get_meta("level"))) - double(height_offset);
			ip.sill = MAX(ip.sill, 1.0); // a level needs a sill to hold it (at least the entry node)
		}
		if (ip.area > 0.0 || ip.sill > 0.0) {
			pts.push_back(ip);
		}
	}
	// Bar guides: resistant rock held at the line's heights (and down its apron), as sill markers are.
	LocalVector<TerrainGuide3D *> guides;
	_guides(guides);
	for (TerrainGuide3D *g : guides) {
		if (!g->is_enabled() || g->get_mode() != TerrainGuide3D::MODE_BAR) {
			continue;
		}
		for (const TerrainGuide3D::BarPoint &b : g->get_bar_points()) {
			InflowPoint ip;
			ip.position = b.position;
			ip.sill = MAX(double(b.radius), 1.0);
			ip.level = double(b.level) - double(height_offset);
			ip.slope = double(b.slope);
			ip.side = b.side;
			pts.push_back(ip);
		}
	}
	return pts;
}

void TerrainGenerator3D::_guides(LocalVector<TerrainGuide3D *> &r_out, Node *p_node) const {
	const Node *node = p_node ? p_node : this;
	for (int i = 0; i < node->get_child_count(); i++) {
		Node *c = node->get_child(i);
		if (TerrainGuide3D *g = Object::cast_to<TerrainGuide3D>(c)) {
			r_out.push_back(g);
		}
		if (Object::cast_to<TerrainGenerator3D>(c)) {
			continue; // another generator's (a nest's) guides are its own
		}
		_guides(r_out, c);
	}
}

// The node each inflow enters at on a p_nx x p_ny grid of p_dx spacing: the one under the marker, or, when that is
// an outlet (an open map edge or the sea), the nearest node within 8 that is not, so the water runs over the land.
void TerrainGenerator3D::_inflow_grid(const LocalVector<InflowPoint> &p_points, int p_nx, int p_ny, double p_dx, const uint8_t *p_outlet, LocalVector<double> &r_area, LocalVector<double> &r_sill, LocalVector<double> &r_level, LocalVector<double> *r_water) const {
	r_area.resize(p_nx * p_ny);
	memset(r_area.ptr(), 0, sizeof(double) * p_nx * p_ny);
	if (r_water) {
		r_water->resize(p_nx * p_ny);
		memset(r_water->ptr(), 0, sizeof(double) * p_nx * p_ny);
	}
	r_sill.clear();
	r_level.clear();
	auto outlet = [&](int x, int z) {
		return (p_outlet && p_outlet[z * p_nx + x]) || ((outlet_edges & 1) && x == 0) || ((outlet_edges & 2) && x == p_nx - 1) || ((outlet_edges & 4) && z == 0) || ((outlet_edges & 8) && z == p_ny - 1);
	};
	for (const InflowPoint &ip : p_points) {
		const int cx = CLAMP(int(Math::round((ip.position.x - result_rect.position.x) / p_dx)), 0, p_nx - 1);
		const int cz = CLAMP(int(Math::round((ip.position.y - result_rect.position.y) / p_dx)), 0, p_ny - 1);
		int best = -1, best_d = 1 << 30;
		for (int z = MAX(cz - 8, 0); z <= MIN(cz + 8, p_ny - 1); z++) {
			for (int x = MAX(cx - 8, 0); x <= MIN(cx + 8, p_nx - 1); x++) {
				const int d = (x - cx) * (x - cx) + (z - cz) * (z - cz);
				if (d < best_d && !outlet(x, z)) {
					best = z * p_nx + x;
					best_d = d;
				}
			}
		}
		if (best >= 0) {
			r_area[best] += ip.area * ip.erosion;
			if (r_water) {
				(*r_water)[best] += ip.area;
			}
			if (ip.sill > 0.0) {
				// A sill of resistant rock round the entry: full within the radius, at least the entry node itself.
				if (r_sill.is_empty()) {
					r_sill.resize(p_nx * p_ny);
					memset(r_sill.ptr(), 0, sizeof(double) * p_nx * p_ny);
				}
				const int bx = best % p_nx, bz = best / p_nx;
				// An apron (slope > 0): past the core the rock falls away at that rise over run, straight out to the side
				// (or all round), out to where it reaches the floor: a rock slope, not a wall or terraces.
				const bool apron = ip.slope > 0.0 && !Math::is_nan(ip.level);
				const double reach = apron ? ip.sill + MIN(MAX(ip.level, 0.0) / ip.slope, 1024.0) : ip.sill;
				const int rc = int(Math::ceil(reach / p_dx));
				for (int z = MAX(bz - rc, 0); z <= MIN(bz + rc, p_ny - 1); z++) {
					for (int x = MAX(bx - rc, 0); x <= MIN(bx + rc, p_nx - 1); x++) {
						const double dd = Math::sqrt(double((x - bx) * (x - bx) + (z - bz) * (z - bz))) * p_dx;
						double lv = ip.level;
						if (dd > MAX(ip.sill, 0.5 * p_dx)) {
							if (!apron || dd > reach) {
								continue;
							}
							if (ip.side != Vector2()) {
								// A strip straight out to the side, as wide as the points' spacing (no spread along the line,
								// so a lip left clear stays clear).
								const double vx = double(x - bx) * p_dx, vz = double(z - bz) * p_dx;
								if (double(ip.side.x) * vx + double(ip.side.y) * vz <= 0.0 || Math::abs(double(ip.side.y) * vx - double(ip.side.x) * vz) > MAX(ip.sill, 24.0)) {
									continue;
								}
							}
							lv = ip.level - ip.slope * (dd - ip.sill);
						}
						r_sill[z * p_nx + x] = 1.0;
						if (!Math::is_nan(lv)) {
							if (r_level.is_empty()) {
								r_level.resize(p_nx * p_ny);
								for (uint32_t k = 0; k < r_level.size(); k++) {
									r_level[k] = NAN;
								}
							}
							double &cur = r_level[z * p_nx + x];
							cur = apron && !Math::is_nan(cur) ? MAX(cur, lv) : lv;
						}
					}
				}
			}
		}
	}
}

// Where land beyond the map drains in: position (on the ground) and area (m2), one per node.
Array TerrainGenerator3D::get_inflow_cells() const {
	Array out;
	for (uint32_t i = 0; i < inflow_cells.size(); i++) {
		if (inflow_cells[i] > 0.0f) {
			Dictionary d;
			Vector3 p = _cell_position(int(i));
			p.y = heights[i];
			d["position"] = p;
			d["area"] = inflow_cells[i];
			out.push_back(d);
		}
	}
	return out;
}

void TerrainGenerator3D::_make_lakes(const LocalVector<uint8_t> &p_sea) {
	const int n = nx * ny;
	crest_baked.store(false, std::memory_order_release);
	crest_weight.clear();
	crest_rock.clear();
	lake_info.clear();
	water_body.resize(n);
	water_depth.clear();
	for (int i = 0; i < n; i++) {
		water_body[i] = p_sea[i] ? 1 : 0;
	}
	std::vector<uint8_t> taken(n);
	for (int i = 0; i < n; i++) {
		taken[i] = p_sea[i];
	}
	if (!glacial_ice.is_empty()) {
		_basin_lakes(taken);
	}
	if (lake_count <= 0 && lakes.is_empty()) {
		return;
	}
	TerrainCoast::LakeParams lp;
	lp.nx = nx;
	lp.ny = ny;
	lp.dx = cell_size;
	lp.min_area = lake_min_area;
	lp.runoff = (runoff_n > 0 ? runoff_mean : double(river_runoff)) * 1.0e-3;
	lp.evaporation = lake_evaporation * 1.0e-3;
	lp.max_cells = MAX(n / 4, 16);
	std::vector<float> before(n);
	LocalVector<Vector2i> sites;
	const double default_face = lp.face_slope;
	auto try_site = [&](int32_t p_site, real_t p_depth, const char **r_why = nullptr, double p_face = -1.0) -> bool {
		lp.dam_height = p_depth;
		lp.face_slope = p_face > 0.0 ? p_face : default_face;
		lp.dam_half_width = MAX(10.0 * p_depth, 3.0 * cell_size);
		memcpy(before.data(), heights.ptr(), sizeof(float) * n);
		TerrainCoast::Lake lake;
		if (!TerrainCoast::make_lake(lp, p_site, receivers.ptr(), channel_area.ptr(), taken.data(), heights.ptr(), lake, r_why)) {
			return false;
		}
		const int k = int(lake_info.size());
		LakeInfo info;
		info.level = lake.level;
		info.bed = lake.bed;
		info.outlet = lake.outlet;
		info.dam = lake.dam;
		info.catchment = lake.catchment;
		info.endorheic = lake.endorheic;
		info.cells = int(lake.cells.size());
		for (int32_t c : lake.outflow) {
			info.outflow.push_back(c);
		}
		info.lo = Vector2i(nx, ny);
		info.hi = Vector2i(-1, -1);
		for (int32_t c : lake.cells) {
			water_body[c] = 2 + k;
			taken[c] = 1;
			const Vector2i p(c % nx, c / nx);
			info.lo = info.lo.min(p);
			info.hi = info.hi.max(p);
		}
		for (int i = 0; i < n; i++) {
			if (heights[i] != before[i]) {
				taken[i] = 1; // the dam
			}
		}
		lake_info.push_back(info);
		sites.push_back(Vector2i(p_site % nx, p_site / nx));
		return true;
	};
	// Markers: the dam on the valley floor nearest each (a cell within three with at least a quarter of the most
	// drainage area there, so a marker on a slope finds the stream below it without sliding down the valley).
	for (int m = 0; m < lakes.size(); m++) {
		Node3D *marker = Object::cast_to<Node3D>(get_node_or_null(lakes[m]));
		if (!marker) {
			WARN_PRINT(vformat("TerrainGenerator3D: lake marker %s is not a Node3D in the tree; no lake made.", String(lakes[m])));
			continue;
		}
		const Vector3 p = marker->get_global_position();
		const int cx = int(Math::round((p.x - result_rect.position.x) / cell_size));
		const int cz = int(Math::round((p.z - result_rect.position.y) / cell_size));
		float most = 0.0f;
		for (int z = MAX(cz - 3, 0); z <= MIN(cz + 3, ny - 1); z++) {
			for (int x = MAX(cx - 3, 0); x <= MIN(cx + 3, nx - 1); x++) {
				most = MAX(most, channel_area[z * nx + x]);
			}
		}
		int32_t best = -1;
		int best_d = 1 << 30;
		for (int z = MAX(cz - 3, 0); z <= MIN(cz + 3, ny - 1); z++) {
			for (int x = MAX(cx - 3, 0); x <= MIN(cx + 3, nx - 1); x++) {
				const int i = z * nx + x;
				const int d = (x - cx) * (x - cx) + (z - cz) * (z - cz);
				if (!taken[i] && channel_area[i] >= 0.25f * most && d < best_d) {
					best = i;
					best_d = d;
				}
			}
		}
		const real_t depth = marker->has_meta("depth") ? real_t(marker->get_meta("depth")) : lake_depth;
		const char *why = nullptr;
		if (cx < 0 || cz < 0 || cx >= nx || cz >= ny) {
			why = "it stands outside the generated area";
		} else if (best < 0) {
			why = "no free valley floor within three cells (it is in the sea, in another lake, or on a ridge)";
		} else if (!try_site(best, depth, &why, _marker_face_slope(marker)) && !why) {
			why = "no lake formed";
		}
		if (why) {
			WARN_PRINT(vformat("TerrainGenerator3D: lake marker %s at (%.0f, %.0f) made no lake: %s.", marker->get_name(), p.x, p.z, why));
		}
	}
	if (lake_count <= 0) {
		return;
	}
	std::vector<double> to_sea;
	if (has_sea) {
		TerrainCoast::distance(nx, ny, cell_size, p_sea.ptr(), to_sea);
	}
	const double keep_off = MAX(10.0 * lake_depth, 3.0 * cell_size) * 2.0;
	std::vector<std::pair<uint32_t, int32_t>> candidates;
	for (int i = 0; i < n; i++) {
		if (taken[i] || channel_area[i] < lake_catchment || receivers[i] == i) {
			continue;
		}
		if (heights[i] < result_min + 0.5 * lake_depth || (has_sea && to_sea[i] < keep_off)) {
			continue;
		}
		candidates.push_back({ TerrainHydraulic::hash(uint32_t(i) * 0x9E3779B9u ^ (uint32_t(seed) * 0x85EBCA6Bu + 0x1A2B3C4Du)), i });
	}
	std::sort(candidates.begin(), candidates.end());
	// Probe up to 512 of them (each dam tried and taken back) and build the largest lakes first.
	const real_t spacing = lake_spacing / cell_size;
	std::vector<std::pair<int, int32_t>> probes;
	for (uint32_t c = 0; c < candidates.size() && c < 512; c++) {
		const int32_t site = candidates[c].second;
		lp.dam_height = lake_depth;
		lp.dam_half_width = MAX(10.0 * lake_depth, 3.0 * cell_size);
		TerrainCoast::Lake lake;
		memcpy(before.data(), heights.ptr(), sizeof(float) * n);
		if (TerrainCoast::make_lake(lp, site, receivers.ptr(), channel_area.ptr(), taken.data(), heights.ptr(), lake)) {
			probes.push_back({ -int(lake.cells.size()), int32_t(c) });
			memcpy(heights.ptr(), before.data(), sizeof(float) * n);
		}
	}
	std::sort(probes.begin(), probes.end());
	int made = 0;
	for (const std::pair<int, int32_t> &pr : probes) {
		if (made >= lake_count) {
			break;
		}
		const int32_t site = candidates[pr.second].second;
		const Vector2i p(site % nx, site / nx);
		bool near = taken[site] != 0;
		for (uint32_t k = 0; k < sites.size() && !near; k++) {
			near = Vector2(p - sites[k]).length() < spacing;
		}
		if (!near && try_site(site, lake_depth)) {
			made++;
		}
	}
}

// Rivers' routing with the water in it: lake cells drain to their lake's outlet (or nowhere, for a lake with no
// outflow), a col outlet to the cell below it, the sea ends everything. The area is accumulated in topological
// order (Kahn). For tracing, lake cells end the rivers that reach them.
void TerrainGenerator3D::_route_rivers() {
	const int n = nx * ny;
	LocalVector<int32_t> rec2;
	rec2.resize(n);
	memcpy(rec2.ptr(), receivers.ptr(), sizeof(int32_t) * n);
	for (int i = 0; i < n; i++) {
		const int32_t b = water_body.size() == uint32_t(n) ? water_body[i] : 0;
		if (b == 1) {
			rec2[i] = i;
		} else if (b >= 2) {
			const LakeInfo &l = lake_info[b - 2];
			rec2[i] = l.outlet >= 0 ? l.outlet : i;
		}
	}
	// Over a col the water follows the flood's path out of the basin, not the old drainage (which led back in).
	for (uint32_t k = 0; k < lake_info.size(); k++) {
		const LocalVector<int32_t> &path = lake_info[k].outflow;
		for (uint32_t q = 0; q + 1 < path.size(); q++) {
			rec2[path[q]] = path[q + 1];
		}
	}
	river_area.resize(n);
	LocalVector<int32_t> indeg;
	indeg.resize(n);
	memset(indeg.ptr(), 0, sizeof(int32_t) * n);
	for (int i = 0; i < n; i++) {
		river_area[i] = float(double(cell_size) * cell_size + (inflow_cells.is_empty() ? 0.0 : double(inflow_cells[i])));
		if (rec2[i] != i) {
			indeg[rec2[i]]++;
		}
	}
	LocalVector<int32_t> queue;
	queue.reserve(n);
	for (int i = 0; i < n; i++) {
		if (indeg[i] == 0) {
			queue.push_back(i);
		}
	}
	for (uint32_t q = 0; q < queue.size(); q++) {
		const int32_t i = queue[q];
		const int32_t r = rec2[i];
		if (r != i) {
			river_area[r] += river_area[i];
			if (--indeg[r] == 0) {
				queue.push_back(r);
			}
		}
	}
	_route_runoff(rec2, queue);
	river_receivers = rec2;
	water_depth.resize(n);
	for (int i = 0; i < n; i++) {
		const int32_t b = water_body[i];
		if (b >= 1) {
			river_receivers[i] = i;
		}
		const double level = b == 1 ? double(result_min) : (b >= 2 ? double(lake_info[b - 2].level) : -1e30);
		water_depth[i] = float(MAX(level - double(heights[i]), 0.0));
	}
	// The ring of three cells around each lake (and the lake itself) carries its level, for _ground().
	lake_rim.clear();
	lake_rim_weight.clear();
	if (!lake_info.is_empty()) {
		lake_rim.resize(n);
		lake_rim_weight.resize(n);
		for (int i = 0; i < n; i++) {
			lake_rim[i] = Math::NaN;
			lake_rim_weight[i] = 0.0f;
		}
		for (int i = 0; i < n; i++) {
			const int32_t b = water_body[i];
			if (b < 2) {
				continue;
			}
			const float level = lake_info[b - 2].level;
			const int x = i % nx;
			const int z = i / nx;
			for (int zz = MAX(z - 3, 0); zz <= MIN(z + 3, ny - 1); zz++) {
				for (int xx = MAX(x - 3, 0); xx <= MIN(x + 3, nx - 1); xx++) {
					float &r = lake_rim[zz * nx + xx];
					r = Math::is_nan(r) ? level : MAX(r, level);
					const int d = MAX(Math::abs(zz - z), Math::abs(xx - x));
					lake_rim_weight[zz * nx + xx] = MAX(lake_rim_weight[zz * nx + xx], CLAMP((3.0f - d) / 2.0f, 0.0f, 1.0f));
				}
			}
		}
	}
}

// 1 on dry ground, falling to 0 under more than a few metres of water: the erosion detail and the tile erosion
// stay off the seabed and the lake beds.
float TerrainGenerator3D::_water_fade(real_t p_x, real_t p_z) const {
	if (water_depth.is_empty() || (!has_sea && lake_info.is_empty())) {
		return 1.0f;
	}
	const float d = _sample(water_depth, p_x, p_z);
	if (Math::is_nan(d)) {
		return 1.0f;
	}
	const float t = CLAMP((d - 0.5f) / 2.5f, 0.0f, 1.0f);
	return 1.0f - t * t * (3.0f - 2.0f * t);
}

// A lake's outline as a flat mesh (node-local, around p_origin): the grid quads with a corner under it and no corner
// on lower ground outside it (so the surface stops at the outlet instead of hanging over the valley below).
Ref<ArrayMesh> TerrainGenerator3D::_lake_outline(int p_lake, const Vector3 &p_origin) const {
	const LakeInfo &l = lake_info[p_lake];
	const int32_t id = 2 + p_lake;
	PackedVector3Array verts;
	PackedVector3Array norms;
	for (int z = MAX(l.lo.y - 1, 0); z <= MIN(l.hi.y, ny - 2); z++) {
		for (int x = MAX(l.lo.x - 1, 0); x <= MIN(l.hi.x, nx - 2); x++) {
			const int c[4] = { z * nx + x, z * nx + x + 1, (z + 1) * nx + x, (z + 1) * nx + x + 1 };
			bool wet = false;
			bool ok = true;
			for (int k = 0; k < 4; k++) {
				if (water_body[c[k]] == id) {
					wet = true;
				} else if (heights[c[k]] < l.level) {
					ok = false;
				}
			}
			if (!wet || !ok) {
				continue;
			}
			const real_t x0 = result_rect.position.x + x * result_cell - p_origin.x;
			const real_t z0 = result_rect.position.y + z * result_cell - p_origin.z;
			const real_t x1 = x0 + result_cell;
			const real_t z1 = z0 + result_cell;
			// Clockwise seen from above (Godot's front faces).
			const Vector3 q[6] = { Vector3(x0, 0, z0), Vector3(x1, 0, z0), Vector3(x0, 0, z1), Vector3(x1, 0, z0), Vector3(x1, 0, z1), Vector3(x0, 0, z1) };
			for (int k = 0; k < 6; k++) {
				verts.push_back(q[k]);
				norms.push_back(Vector3(0, 1, 0));
			}
		}
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (verts.is_empty()) {
		return mesh;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = norms;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

// A point surely on a lake: its cell farthest from the shore (the pole of inaccessibility on the grid).
Vector3 TerrainGenerator3D::_lake_center(int p_lake) const {
	const LakeInfo &l = lake_info[p_lake];
	const int32_t id = 2 + p_lake;
	const int x0 = MAX(l.lo.x - 1, 0);
	const int z0 = MAX(l.lo.y - 1, 0);
	const int w = MIN(l.hi.x + 1, nx - 1) - x0 + 1;
	const int h = MIN(l.hi.y + 1, ny - 1) - z0 + 1;
	std::vector<uint8_t> dry(w * h);
	for (int z = 0; z < h; z++) {
		for (int x = 0; x < w; x++) {
			dry[z * w + x] = water_body[(z0 + z) * nx + x0 + x] != id;
		}
	}
	std::vector<double> dist;
	TerrainCoast::distance(w, h, result_cell, dry.data(), dist);
	int best = -1;
	for (int i = 0; i < w * h; i++) {
		if (!dry[i] && (best < 0 || dist[i] > dist[best])) {
			best = i;
		}
	}
	if (best < 0) {
		return Vector3(Math::NaN, l.level, Math::NaN);
	}
	return Vector3(result_rect.position.x + (x0 + best % w) * result_cell, l.level, result_rect.position.y + (z0 + best / w) * result_cell);
}

// Each lake: level, bed, depth, area (m^2), catchment (m^2), endorheic, center (on the water), rect (world XZ),
// dam (its spillway cell, on the ground), outlet (where the water leaves; absent with no outflow).
Array TerrainGenerator3D::get_lake_results() const {
	Array out;
	for (uint32_t k = 0; k < lake_info.size(); k++) {
		const LakeInfo &l = lake_info[k];
		Dictionary d;
		d["level"] = l.level;
		d["bed"] = l.bed;
		d["depth"] = l.level - l.bed;
		d["area"] = real_t(l.cells) * result_cell * result_cell;
		d["catchment"] = l.catchment;
		d["endorheic"] = l.endorheic;
		const Rect2 r(result_rect.position.x + l.lo.x * result_cell, result_rect.position.y + l.lo.y * result_cell, (l.hi.x - l.lo.x) * result_cell, (l.hi.y - l.lo.y) * result_cell);
		d["rect"] = r;
		d["center"] = _lake_center(int(k));
		Vector3 dam = _cell_position(l.dam);
		dam.y = heights[l.dam];
		d["dam"] = dam;
		if (l.outlet >= 0) {
			Vector3 o = _cell_position(l.outlet);
			o.y = heights[l.outlet];
			d["outlet"] = o;
		}
		out.push_back(d);
	}
	return out;
}

// Lakes in the rock basins the last glaciation left (cirques, overdeepened troughs): every closed basin of the ground
// at least lake_min_area in size and 1 m deep fills to its spill point (Priority-Flood, Barnes et al. 2014), and
// spills over its lowest rim cell, which the rivers below already leave by.
void TerrainGenerator3D::_basin_lakes(std::vector<uint8_t> &r_taken, const uint8_t *p_want, double p_min_area) {
	const double min_area = p_min_area >= 0.0 ? p_min_area : double(lake_min_area);
	const int n = nx * ny;
	std::vector<float> fill(heights.ptr(), heights.ptr() + n);
	std::vector<uint8_t> closed(n, 0);
	typedef std::pair<float, int32_t> Item;
	std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
	for (int i = 0; i < n; i++) {
		if (receivers[i] == i || r_taken[i]) {
			closed[i] = 1;
			heap.push(Item(fill[i], i));
		}
	}
	static const int DX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
	static const int DZ[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
	while (!heap.empty()) {
		const Item it = heap.top();
		heap.pop();
		const int32_t c = it.second;
		const int x = c % nx, z = c / nx;
		for (int k = 0; k < 8; k++) {
			const int xx = x + DX[k], zz = z + DZ[k];
			if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
				continue;
			}
			const int j = zz * nx + xx;
			if (closed[j]) {
				continue;
			}
			closed[j] = 1;
			fill[j] = MAX(fill[j], fill[c]);
			heap.push(Item(fill[j], j));
		}
	}
	std::vector<int32_t> comp(n, -1);
	std::vector<int32_t> cells;
	for (int s0 = 0; s0 < n; s0++) {
		if (comp[s0] >= 0 || r_taken[s0] || fill[s0] - heights[s0] <= 0.01f) {
			continue;
		}
		cells.clear();
		cells.push_back(s0);
		comp[s0] = s0;
		float deepest = 0.0f;
		int32_t bottom = s0;
		bool iced = false;
		for (size_t q = 0; q < cells.size(); q++) {
			const int32_t c = cells[q];
			iced = iced || (p_want ? p_want[c] != 0 : glacial_ice[c] > 1.0f);
			const float d = fill[c] - heights[c];
			if (d > deepest) {
				deepest = d;
				bottom = c;
			}
			const int x = c % nx, z = c / nx;
			for (int k = 0; k < 8; k++) {
				const int xx = x + DX[k], zz = z + DZ[k];
				if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
					continue;
				}
				const int j = zz * nx + xx;
				if (comp[j] < 0 && !r_taken[j] && fill[j] - heights[j] > 0.01f) {
					comp[j] = s0;
					cells.push_back(j);
				}
			}
		}
		// Only basins the ice wore (the rivers' own hollows fill with sediment as they always have), or the touch-ups made.
		if (!iced || deepest < 1.0f || double(cells.size()) * cell_size * cell_size < min_area) {
			continue;
		}
		// Out of the basin down the receivers (laid on the filled surface): the first cell outside is the sill.
		int32_t outlet = bottom;
		for (int guard = 0; guard < n && comp[outlet] == s0 && receivers[outlet] != outlet; guard++) {
			outlet = receivers[outlet];
		}
		if (comp[outlet] == s0) {
			continue;
		}
		const int k = int(lake_info.size());
		LakeInfo info;
		info.level = fill[bottom];
		info.bed = heights[bottom];
		info.outlet = outlet;
		info.dam = outlet;
		// The largest drainage through any of its cells (a river crossing the lake), the outlet's own at least.
		float through = channel_area[outlet];
		for (int32_t c : cells) {
			through = MAX(through, channel_area[c]);
		}
		info.catchment = through;
		info.cells = int(cells.size());
		info.lo = Vector2i(nx, ny);
		info.hi = Vector2i(-1, -1);
		for (int32_t c : cells) {
			water_body[c] = 2 + k;
			r_taken[c] = 1;
			const Vector2i p(c % nx, c / nx);
			info.lo = info.lo.min(p);
			info.hi = info.hi.max(p);
		}
		lake_info.push_back(info);
	}
}

real_t TerrainGenerator3D::get_glacier_depth(const Vector3 &p_global_position) const {
	if (nx <= 0 || glacial_ice.size() != uint32_t(nx * ny)) {
		return 0.0;
	}
	const int x = CLAMP(int(Math::round((p_global_position.x - result_rect.position.x) / result_cell)), 0, nx - 1);
	const int z = CLAMP(int(Math::round((p_global_position.z - result_rect.position.y) / result_cell)), 0, ny - 1);
	return glacial_ice[z * nx + x];
}

// Height of the water surface over a point (the sea's or a lake's), NaN on dry ground or outside.
real_t TerrainGenerator3D::get_water_level(const Vector3 &p_global_position) const {
	if (nx <= 0 || water_body.size() != uint32_t(nx * ny)) {
		return Math::NaN;
	}
	const int x = int(Math::round((p_global_position.x - result_rect.position.x) / result_cell));
	const int z = int(Math::round((p_global_position.z - result_rect.position.y) / result_cell));
	if (x < 0 || z < 0 || x >= nx || z >= ny) {
		return Math::NaN;
	}
	const int32_t b = water_body[z * nx + x];
	return b == 1 ? real_t(result_min) : (b >= 2 ? lake_info[b - 2].level : real_t(Math::NaN));
}

real_t TerrainGenerator3D::get_water_depth(const Vector3 &p_global_position) const {
	const real_t level = get_water_level(p_global_position);
	if (Math::is_nan(level)) {
		return 0.0;
	}
	return MAX(level - _ground(p_global_position.x, p_global_position.z), real_t(0.0));
}

Ref<Image> TerrainGenerator3D::get_water_image() const {
	return _grid_image(water_depth);
}

// The water: one PhysXWaterSurface3D (by name) for the sea, at sea level over the whole rectangle with its seabed
// read from the ground and shore waves on, and one per lake, at its level and cut to its outline. Without the PhysX
// module, plain MeshInstance3D sheets. Call before build_river_paths() so rivers ending in them get mouth_target.
// The water sheet's material when PhysX is not built in (no PhysXWaterSurface3D): still, clear water, as
// PhysXParticleFluid3D's liquid. A volume (not thin-walled), so the surface refracts into the water under it and
// the path tracer carries the ray through; its attenuation is PhysXWaterSurface3D's medium (absorption
// 0.202, 0.058, 0.026 per metre, measured open sea: exp(-sigma) over the 1 m distance), so a lake shades the same either way.
static Ref<StandardMaterial3D> make_still_water_material() {
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_albedo(Color(1, 1, 1));
	m->set_roughness(0.03f);
	m->set_specular(0.354f); // F0 0.02, water's IOR 1.333
	m->set_feature(BaseMaterial3D::FEATURE_TRANSMISSION, true);
	m->set_transmission(1.0f);
	m->set_transmission_thin_walled(false);
	m->set_transmission_ior(1.333f);
	m->set_transmission_attenuation_color(Color(0.817f, 0.944f, 0.974f));
	m->set_transmission_attenuation_distance(1.0f);
	return m;
}

Array TerrainGenerator3D::build_water(Node *p_parent) {
	Array nodes;
	ERR_FAIL_NULL_V(p_parent, nodes);
	ERR_FAIL_COND_V_MSG(!has_result(), nodes, "TerrainGenerator3D: call generate() first.");
	const bool physx = ClassDB::class_exists("PhysXWaterSurface3D");
	const Ref<StandardMaterial3D> still_water = physx ? Ref<StandardMaterial3D>() : make_still_water_material();
	Node3D *parent3d = Object::cast_to<Node3D>(p_parent);
	const Transform3D to_local = parent3d && parent3d->is_inside_tree() ? parent3d->get_global_transform().affine_inverse() : Transform3D();
	auto make = [&](const String &p_name, const Vector3 &p_world, const Ref<Mesh> &p_sheet) -> Node3D * {
		Node3D *w = physx ? Object::cast_to<Node3D>(ClassDB::instantiate("PhysXWaterSurface3D")) : nullptr;
		if (!w) {
			// Built without PhysX: a still sheet with clear water's material, not a bare grey mesh.
			MeshInstance3D *mi = memnew(MeshInstance3D);
			mi->set_mesh(p_sheet);
			mi->set_material_override(still_water);
			w = mi;
		}
		w->set_name(p_name);
		w->set_position(to_local.xform(p_world));
		return w;
	};
	auto attach = [&](Node3D *p_node) {
		p_parent->add_child(p_node, true);
		if (Engine::get_singleton()->is_editor_hint()) {
			p_node->set_owner(p_parent->get_owner() ? p_parent->get_owner() : p_parent);
		}
		nodes.push_back(p_node);
	};
	sea_node = ObjectID();
	lake_nodes.clear();
	if (has_sea) {
		Ref<PlaneMesh> plane;
		plane.instantiate();
		plane->set_size(result_rect.size);
		const Vector2 c = result_rect.get_center();
		Node3D *sea = make("Sea", Vector3(c.x, result_min, c.y), plane);
		if (physx) {
			const real_t extent = MAX(result_rect.size.x, result_rect.size.y);
			sea->set("domain_size", result_rect.size);
			sea->set("grid_resolution", CLAMP(int(extent / 16.0), 128, 512));
			sea->set("water_level", 0.0);
			// Past the simulated square the water is open sea of the constant depth: the seabed's mean depth along the
			// rectangle's edge, so there is no step in colour or waves at its border.
			double edge_depth = 0.0;
			int edge_count = 0;
			for (int i = 0; i < nx * ny; i++) {
				const int x = i % nx;
				const int z = i / nx;
				if ((x == 0 || z == 0 || x == nx - 1 || z == ny - 1) && water_body[i] == 1) {
					edge_depth += water_depth[i];
					edge_count++;
				}
			}
			sea->set("depth", MAX(edge_count > 0 ? edge_depth / edge_count : double(result_min - sea_bottom), 1.0));
			sea->set("seabed_from_floor", true);
			sea->set("shore_waves", true);
			sea->set("render_extent", MAX(extent * 8.0, real_t(20000.0)));
			// Past the square it is open sea, its waves in three cascades, its wind from the weather when there is one.
			sea->set("open_sea_beyond", true);
			sea->set("wave_cascades", 3);
			sea->set("follow_weather", true);
			// The astronomical tide at the weather's clock (PhysXWaterSurface3D tide_*, a tide gauge's harmonic constants).
			sea->set("tide_enabled", true);
		}
		attach(sea);
		if (physx && is_inside_tree() && sea->is_inside_tree()) {
			// The sea measures its bed through this terrain where no collision is loaded (and closes its holes).
			sea->set("terrain_source", sea->get_path_to(this));
		}
		sea_node = sea->get_instance_id();
	}
	for (uint32_t k = 0; k < lake_info.size(); k++) {
		const LakeInfo &l = lake_info[k];
		const Vector2 c((l.lo.x + l.hi.x) * 0.5 * result_cell + result_rect.position.x, (l.lo.y + l.hi.y) * 0.5 * result_cell + result_rect.position.y);
		const Vector3 origin(c.x, l.level, c.y);
		Ref<ArrayMesh> outline = _lake_outline(int(k), origin);
		Node3D *lake = make(vformat("Lake%d", k), origin, outline);
		if (physx) {
			const real_t extent = MAX(l.hi.x - l.lo.x, l.hi.y - l.lo.y) * result_cell;
			lake->set("surface_mesh", outline);
			lake->set("grid_resolution", CLAMP(int(extent / 4.0), 64, 256));
			lake->set("water_level", 0.0);
			lake->set("depth", MAX(l.level - l.bed, real_t(1.0)));
			lake->set("seabed_from_floor", true);
			lake->set("render_extent", 0.0);
			lake->set("wind_speed", 4.0);
			lake->set("follow_weather", true);
		}
		lake->set_meta("level", l.level);
		attach(lake);
		lake_nodes.push_back(lake->get_instance_id());
	}
	return nodes;
}

// Mean discharge (m^3/s) of a drainage area (m^2) at river_runoff.
real_t TerrainGenerator3D::get_discharge(real_t p_area) const {
	return p_area * river_runoff * 1.0e-3 / 31557600.0;
}

// Rivers draining at least p_min_area m^2, trunk rivers first. Each is a Dictionary: points (world, head to mouth,
// on the ground), widths (m, hydraulic geometry w = a Q^0.5, Leopold and Maddock 1953), areas, discharge (m^3/s at
// the mouth), own_discharge (that minus its tributaries'), joins (index of the river it joins, -1 at an outlet).
// p_karst (default): with the karst's stream sinks and springs (WorldCaves, "Karst sinks and springs" in
// docs/ideas/terrain-generation.md); false: the rivers as the ground drains, which a cave producer fits its sinks to.
Array TerrainGenerator3D::get_rivers(real_t p_min_area, bool p_karst) const {
	return _rivers(p_min_area, false, p_karst);
}

Array TerrainGenerator3D::_rivers(real_t p_min_area, bool p_cells, bool p_karst) const {
	Array out;
	const int n = nx * ny;
	if (nx <= 0 || river_receivers.size() != uint32_t(n) || river_area.size() != uint32_t(n)) {
		return out;
	}
	std::vector<TerrainGeology::River> rivers;
	TerrainGeology::rivers(n, river_area.ptr(), river_receivers.ptr(), MAX(double(p_min_area), double(result_cell * result_cell)), rivers);
	// Water cells end rivers, so one with enough area of its own would start a river of one cell: drop those (they
	// have no tributaries) and renumber the joins.
	{
		std::vector<int> index(rivers.size(), -1);
		std::vector<TerrainGeology::River> kept;
		for (uint32_t r = 0; r < rivers.size(); r++) {
			if (rivers[r].cells.size() >= 2) {
				index[r] = int(kept.size());
				kept.push_back(std::move(rivers[r]));
			}
		}
		for (TerrainGeology::River &rv : kept) {
			rv.joins = rv.joins >= 0 ? index[rv.joins] : -1;
		}
		rivers = std::move(kept);
	}
	// A lake's outflow starts at its outlet. Where a stem runs on up past an outlet (a stream joining right there has
	// more area than any other donor once the lake cells end rivers), the part above becomes a tributary joining at
	// the outlet, and so do the tributaries that joined that part.
	if (!lake_info.is_empty()) {
		std::vector<uint8_t> is_outlet(n, 0);
		for (uint32_t k = 0; k < lake_info.size(); k++) {
			if (lake_info[k].outlet >= 0) {
				is_outlet[lake_info[k].outlet] = 1;
			}
		}
		for (uint32_t r = 0; r < rivers.size(); r++) {
			const std::vector<int32_t> cells = rivers[r].cells;
			const size_t last = rivers[r].joins >= 0 ? cells.size() - 1 : cells.size(); // a junction is not its own
			for (size_t k = 1; k < last; k++) {
				if (!is_outlet[cells[k]]) {
					continue;
				}
				TerrainGeology::River upper;
				upper.cells.assign(cells.begin(), cells.begin() + k + 1);
				upper.joins = int(r);
				rivers[r].cells.assign(cells.begin() + k, cells.end());
				const int ui = int(rivers.size());
				std::vector<uint8_t> in_upper(n, 0);
				for (size_t q = 0; q < k; q++) {
					in_upper[cells[q]] = 1;
				}
				for (TerrainGeology::River &t : rivers) {
					if (t.joins == int(r) && in_upper[t.cells.back()]) {
						t.joins = ui;
					}
				}
				rivers.push_back(std::move(upper));
				break;
			}
		}
	}
	LocalVector<double> own;
	own.resize(rivers.size());
	for (uint32_t r = 0; r < rivers.size(); r++) {
		const TerrainGeology::River &rv = rivers[r];
		// A tributary's mouth is the cell before the junction.
		const int mouth = rv.joins >= 0 && rv.cells.size() > 1 ? rv.cells[rv.cells.size() - 2] : rv.cells.back();
		own[r] = _flow(mouth, river_month);
	}
	for (uint32_t r = 0; r < rivers.size(); r++) {
		if (rivers[r].joins >= 0) {
			const TerrainGeology::River &rv = rivers[r];
			const int mouth = rv.cells.size() > 1 ? rv.cells[rv.cells.size() - 2] : rv.cells.back();
			own[rivers[r].joins] -= _flow(mouth, river_month);
		}
	}
	for (uint32_t r = 0; r < rivers.size(); r++) {
		const TerrainGeology::River &rv = rivers[r];
		const int m = int(rv.cells.size());
		// D8 steps smoothed into a curve (two passes of a 1-2-1 filter), the ends kept.
		std::vector<Vector3> pts(m);
		for (int k = 0; k < m; k++) {
			pts[k] = _cell_position(rv.cells[k]);
		}
		for (int pass = 0; pass < 2 && m > 2; pass++) {
			std::vector<Vector3> tmp = pts;
			for (int k = 1; k < m - 1; k++) {
				tmp[k] = (pts[k - 1] + pts[k] * 2.0 + pts[k + 1]) * 0.25;
			}
			pts = tmp;
		}
		// Along a meandered reach the water follows the channel's own curve (finer than the cells): the run of cells
		// the channel was cut through is replaced by its points, each taking the area of the run's cell at the same
		// fraction along. Callers that want the cells keep one point per cell.
		std::vector<Vector3> spts;
		std::vector<int32_t> scell;
		std::vector<uint8_t> son; // on a channel: the point's height is its water surface already
		spts.reserve(m);
		scell.reserve(m);
		for (int k = 0; k < m; k++) {
			const int ci = !p_cells && channel_of_cell.size() == uint32_t(n) ? channel_of_cell[rv.cells[k]] : -1;
			if (ci < 0 || k == 0) {
				spts.push_back(pts[k]);
				scell.push_back(rv.cells[k]);
				son.push_back(0);
				continue;
			}
			// The river may cross the loops on the grid: it takes the channel from the first cell on it to the last.
			int e = k;
			for (int q = k + 1; q < m; q++) {
				if (channel_of_cell[rv.cells[q]] == ci) {
					e = q;
				}
			}
			const Channel &ch = channels[ci];
			auto nearest = [&](const Vector3 &q) {
				int best = 0;
				real_t bd = 1e30f;
				for (uint32_t t = 0; t < ch.points.size(); t++) {
					const real_t dd = ch.points[t].distance_squared_to(Vector2(q.x, q.z));
					if (dd < bd) {
						bd = dd;
						best = int(t);
					}
				}
				return best;
			};
			// From the reach's head when the river comes in near it, to its foot when it leaves near that (the grid
			// course may cut a corner on to the channel a little way down).
			int a = nearest(pts[k]), b = nearest(pts[e]);
			const Vector2 head = ch.points[0], foot = ch.points[ch.points.size() - 1];
			if (a > 0 && spts.size() > 1) {
				// The grid course ran past the head: back up to its point nearest the head, and take the channel whole.
				int best = -1;
				real_t bd = 4.0f * result_cell;
				for (int q = int(spts.size()) - 1; q >= MAX(int(spts.size()) - 8, 1); q--) {
					const real_t dd = head.distance_to(Vector2(spts[q].x, spts[q].z));
					if (dd < bd) {
						bd = dd;
						best = q;
					}
				}
				if (best >= 0) {
					spts.resize(best + 1);
					scell.resize(best + 1);
					son.resize(best + 1);
					a = 0;
				}
			}
			if (e + 1 < m && foot.distance_to(Vector2(pts[e + 1].x, pts[e + 1].z)) < 4.0f * result_cell) {
				b = int(ch.points.size()) - 1;
			}
			if (b - a >= 2) {
				for (int t = a; t <= b; t++) {
					// The water stands at about 0.6 of the bankfull depth over the bed at ordinary flow.
					spts.push_back(Vector3(ch.points[t].x, ch.bed[t] + 0.6f * ch.dep[t], ch.points[t].y));
					son.push_back(1);
					scell.push_back(rv.cells[k + int(Math::round(double(e - k) * double(t - a) / double(b - a)))]);
				}
			} else {
				for (int t = k; t <= e; t++) {
					spts.push_back(pts[t]);
					scell.push_back(rv.cells[t]);
					son.push_back(0);
				}
			}
			k = e;
		}
		std::vector<float> sstage; // the finer points' own stages (river_course_stage), NaN elsewhere
		// A meandered cut reach's finer points between its cells (_cut_river_channels), so the water follows the bends
		// as the cut does rather than cutting their corners: marked 2, the point already on the channel's course.
		if (!p_cells && river_course.size() == uint32_t(n) && river_course_to.size() == uint32_t(n)) {
			std::vector<Vector3> xp;
			std::vector<int32_t> xc;
			std::vector<uint8_t> xs;
			std::vector<float> xst;
			for (size_t q = 0; q < spts.size(); q++) {
				xp.push_back(spts[q]);
				xc.push_back(scell[q]);
				xs.push_back(son[q]);
				xst.push_back(Math::NaN);
				const int c = scell[q];
				if (son[q] == 0 && q + 1 < spts.size() && son[q + 1] == 0 && river_course_to[c] == scell[q + 1] && !river_course[c].is_empty()) {
					const bool staged_run = river_course_stage.size() == uint32_t(n) && river_course_stage[c].size() == river_course[c].size();
					for (uint32_t i = 0; i < river_course[c].size(); i++) {
						const Vector2 v = river_course[c][i];
						xp.push_back(Vector3(v.x, spts[q].y, v.y));
						xc.push_back(c);
						xs.push_back(2);
						xst.push_back(staged_run ? river_course_stage[c][i] : Math::NaN);
					}
				}
			}
			spts.swap(xp);
			scell.swap(xc);
			son.swap(xs);
			sstage.swap(xst);
		}
		const int sm = int(spts.size());
		PackedVector3Array points;
		PackedFloat32Array widths;
		PackedFloat32Array areas;
		points.resize(sm);
		widths.resize(sm);
		areas.resize(sm);
		real_t last_y = Math::NaN; // a NaN point (ground read past the map) breaks every curve sampler: the last good height
		bool staged = false; // the point before was on a cut channel's surface
		for (int k = 0; k < sm; k++) {
			const real_t a = river_area[scell[k]];
			Vector3 p = spts[k];
			bool staged_now = false;
			if (son[k] != 1) {
				if (son[k] == 0 && river_snap.size() == uint32_t(n) && river_stage.size() == uint32_t(n) && !Math::is_nan(river_stage[scell[k]])) {
					p.x += river_snap[scell[k]].x; // on the channel's course (_cut_river_channels)
					p.z += river_snap[scell[k]].y;
				}
				p.y = _ground(p.x, p.z);
				// On a cut channel: its mean-flow surface (not where a touch-up moved the ground since), held under the
				// banks: the droplet tiles, run after the cut, may have worn the ground beside it lower (a beach at the
				// mouth); the run below keeps it from rising again.
				if (river_stage.size() == uint32_t(n) && river_cut_half.size() == uint32_t(n)) {
					const int c = scell[k];
					// A finer point on a meandered reach: the cut's own stage there (a cell's holds for its point alone).
					const float st = (size_t(k) < sstage.size() && !Math::is_nan(sstage[k])) ? sstage[k] : river_stage[c];
					if (!Math::is_nan(st) && (touch_mask.size() != uint32_t(n) || touch_mask[c] <= 0.0f)) {
						const Vector3 a = spts[MAX(k - 1, 0)], b = spts[MIN(k + 1, sm - 1)];
						Vector2 side(-(b.z - a.z), b.x - a.x);
						side = side.length() > 1e-4f ? side.normalized() * (2.0f * river_cut_half[c]) : Vector2();
						const float bank = MIN(_ground(p.x + side.x, p.z + side.y), _ground(p.x - side.x, p.z - side.y));
						p.y = Math::is_finite(bank) ? MIN(st, bank - 0.05f) : st;
						if (Math::is_finite(last_y) && staged) {
							p.y = MIN(p.y, last_y);
						}
						staged_now = true;
					}
				}
			}
			// At a mouth in the sea or a lake, on the water rather than its bed. The last point sits on the water even
			// where the shore's erosion detail (full strength in the shallowest margin) lifts the ground above it.
			const int32_t b = water_body.size() == uint32_t(n) ? water_body[scell[k]] : 0;
			if (b >= 1) {
				const real_t level = b == 1 ? real_t(result_min) : lake_info[b - 2].level;
				p.y = k == sm - 1 ? level : MAX(p.y, level);
			}
			if (!Math::is_finite(p.y)) {
				const real_t g = _sample(heights, p.x, p.z);
				p.y = Math::is_finite(g) ? g : (Math::is_finite(last_y) ? last_y : real_t(result_min));
			}
			last_y = p.y;
			staged = staged_now;
			points.set(k, p);
			areas.set(k, a);
			widths.set(k, river_width_coefficient * Math::sqrt(_flow(scell[k], river_month)));
		}
		const int mouth = rv.joins >= 0 && m > 1 ? rv.cells[m - 2] : rv.cells[m - 1];
		Dictionary d;
		d["points"] = points;
		d["widths"] = widths;
		d["areas"] = areas;
		d["discharge"] = _flow(mouth, river_month);
		PackedFloat32Array monthly;
		monthly.resize(12);
		for (int m = 0; m < 12; m++) {
			monthly.set(m, _flow(mouth, m));
		}
		d["monthly_discharge"] = monthly;
		d["own_discharge"] = MAX(own[r], 0.0);
		d["joins"] = rv.joins;
		// Where it ends and starts: "sea", "lake" (index in "lake"), "river" (a tributary) or "edge"; "from_lake" is
		// the lake whose outflow it is, -1 for a river rising on land.
		const int32_t end_body = water_body.size() == uint32_t(n) ? water_body[rv.cells[m - 1]] : 0;
		d["ends_in"] = rv.joins >= 0 ? "river" : (end_body == 1 ? "sea" : (end_body >= 2 ? "lake" : "edge"));
		d["lake"] = end_body >= 2 && rv.joins < 0 ? end_body - 2 : -1;
		int from_lake = -1;
		for (uint32_t k = 0; k < lake_info.size(); k++) {
			if (lake_info[k].outlet == rv.cells[0]) {
				from_lake = int(k);
			}
		}
		d["from_lake"] = from_lake;
		if (p_karst) {
			PackedInt32Array pc;
			pc.resize(sm);
			for (int k = 0; k < sm; k++) {
				pc.set(k, scell[k]);
			}
			d["_scell"] = pc;
		}
		if (p_cells) {
			PackedInt32Array cells;
			cells.resize(m);
			for (int k = 0; k < m; k++) {
				cells.set(k, rv.cells[k]);
			}
			d["cells"] = cells;
		}
		out.push_back(d);
	}
	if (p_karst && !p_cells) {
		return _karst_rivers(out);
	}
	return out;
}

// Karst sinks and springs (WorldCaves; Ford and Williams, Karst Hydrogeology and Geomorphology, 2007, ch. 5 and 7).
// Below a swallet a river carries its flow less what the swallet takes (up to its capacity), month by month, all the
// way down; below a resurgence it carries that much more: what the resurgence's swallets took (lagged by whole and
// part months) and its own base flow. A reach left with no water is dry (the blind valley below a sink in the dry
// months), so each river is cut into its wet runs; a spring off every river gets a river of its own down the drainage
// to the first wet one. Heights and channels stay as they are: the dry valley keeps the channel the water cut.
// A spring's outfall to the river below its mouth: water leaving a spring runs down the ground's fall line
// (steepest descent, as the drainage itself is routed), so it lies in the hollow the slope gives it, level across,
// instead of along a straight chord over a side slope. Steps of 1 m along the smoothed downhill gradient until it
// reaches the river's edge, then the river's nearest point; a straight line if the fall line wanders off.
PackedVector3Array TerrainGenerator3D::_outfall_path(const Vector3 &p_mouth, const PackedVector3Array &p_river, int p_a, int p_b, const PackedFloat32Array &p_widths) const {
	auto nearest = [&](const Vector3 &p, real_t &r_d) -> int {
		int best = p_a;
		r_d = 1e30f;
		for (int k = p_a; k <= p_b; k++) {
			const real_t dd = Vector2(p_river[k].x - p.x, p_river[k].z - p.z).length();
			if (dd < r_d) {
				r_d = dd;
				best = k;
			}
		}
		return best;
	};
	real_t d0;
	const int k0 = nearest(p_mouth, d0);
	PackedVector3Array path;
	path.push_back(p_mouth);
	const real_t step = 1.0;
	const real_t e = 2.0; // the gradient over 4 m, so the ground's fine grain does not steer it
	Vector3 p = p_mouth;
	Vector2 dir = Vector2(p_river[k0].x - p.x, p_river[k0].z - p.z).normalized();
	bool reached = false;
	const int max_steps = int(3.0 * d0 / step) + 20;
	for (int i = 0; i < max_steps; i++) {
		const real_t hx = get_height(Vector3(p.x + e, 0, p.z)) - get_height(Vector3(p.x - e, 0, p.z));
		const real_t hz = get_height(Vector3(p.x, 0, p.z + e)) - get_height(Vector3(p.x, 0, p.z - e));
		Vector2 down(-hx, -hz);
		if (down.length() > 1e-4f) {
			// Mostly the fall line, a little momentum so it does not zigzag across a flat.
			dir = (down.normalized() * 0.8f + dir * 0.2f).normalized();
		}
		p = Vector3(p.x + dir.x * step, 0, p.z + dir.y * step);
		p.y = get_height(p);
		real_t dd;
		const int k = nearest(p, dd);
		const real_t half = 0.5f * (k < p_widths.size() ? real_t(p_widths[k]) : real_t(0.0));
		if (dd <= half + 0.5f) {
			path.push_back(p_river[k]);
			reached = true;
			break;
		}
		path.push_back(p);
	}
	if (!reached) {
		return PackedVector3Array({ p_mouth, p_river[k0] });
	}
	return path;
}

// A resurgence's mouth and its flow by month on the river records it feeds, so its water can be followed down a face
// (_spring_falls).
void TerrainGenerator3D::_spring_record(Dictionary &r_river, const double *p_delivered, const WorldResurgence &p_spring) const {
	PackedFloat32Array months;
	months.resize(12);
	for (int m = 0; m < 12; m++) {
		months.set(m, float(p_delivered[m]));
	}
	r_river["spring_flow_months"] = months;
	r_river["spring_mean"] = p_delivered[12];
	r_river["spring_position"] = p_spring.position;
	r_river["spring_direction"] = p_spring.direction;
}

Array TerrainGenerator3D::_karst_rivers(const Array &p_raw) const {
	Array out;
	const int n = nx * ny;
	LocalVector<WorldSwallet> sw;
	LocalVector<WorldResurgence> rs;
	if (WorldContracts::caves()->has_provider() && n > 0 && river_receivers.size() == uint32_t(n) && river_area.size() == uint32_t(n)) {
		const Rect2 rect = Rect2(result_rect.position, Vector2(real_t(nx - 1), real_t(ny - 1)) * result_cell).grow(result_cell);
		WorldContracts::caves()->swallets(rect, sw);
		WorldContracts::caves()->resurgences(rect, rs);
	}
	if (sw.is_empty() && rs.is_empty()) {
		for (int i = 0; i < p_raw.size(); i++) {
			Dictionary d = Dictionary(p_raw[i]).duplicate();
			d.erase("_scell");
			d["swallet"] = -1;
			d["resurgence"] = -1;
			out.push_back(d);
		}
		return out;
	}
	constexpr int M = 13; // the months, then the annual mean
	const int mi = river_month >= 0 ? river_month : 12;
	const double QMIN = 1.0e-3; // m3/s: less is a dry bed
	auto raw_flow = [&](int p_c, int p_m) { return double(_flow(p_c, p_m == 12 ? -1 : p_m)); };
	auto cell_at = [&](const Vector3 &p) {
		const int x = int(Math::round((p.x - result_rect.position.x) / result_cell));
		const int z = int(Math::round((p.z - result_rect.position.y) / result_cell));
		return x >= 0 && z >= 0 && x < nx && z < ny ? z * nx + x : -1;
	};

	// Each swallet on the nearest river point within two cells (or the river's half width there).
	struct Sink {
		int river = -1;
		int point = -1;
		int cell = -1;
		double taken[M] = {};
	};
	LocalVector<Sink> sinks;
	sinks.resize(sw.size());
	for (uint32_t s = 0; s < sw.size(); s++) {
		real_t best = 1e30f;
		for (int r = 0; r < p_raw.size(); r++) {
			const Dictionary d = p_raw[r];
			const PackedVector3Array pts = d["points"];
			const PackedFloat32Array ws = d["widths"];
			for (int k = 0; k < pts.size(); k++) {
				const real_t dd = Vector2(pts[k].x - sw[s].position.x, pts[k].z - sw[s].position.z).length();
				if (dd < best && dd <= MAX(real_t(2.0) * result_cell, real_t(0.5f * ws[k]))) {
					best = dd;
					sinks[s].river = r;
					sinks[s].point = k;
				}
			}
		}
		if (sinks[s].river < 0) {
			print_verbose(vformat("TerrainGenerator3D: swallet %d at %s is on no river; ignored.", sw[s].id, sw[s].position));
			continue;
		}
		const PackedInt32Array sc = Dictionary(p_raw[sinks[s].river])["_scell"];
		sinks[s].cell = sc[sinks[s].point];
		double year = 0.0;
		for (int m = 0; m < 12; m++) {
			sinks[s].taken[m] = MIN(double(MAX(sw[s].capacity, 0.0f)), raw_flow(sinks[s].cell, m));
			year += sinks[s].taken[m] * TerrainRunoff::DAYS[m];
		}
		sinks[s].taken[12] = year / 365.0;
	}

	// What each resurgence delivers.
	struct Spring {
		int cell = -1;
		double delivered[M] = {};
	};
	LocalVector<Spring> springs;
	springs.resize(rs.size());
	for (uint32_t q = 0; q < rs.size(); q++) {
		springs[q].cell = cell_at(rs[q].position);
		for (int m = 0; m < M; m++) {
			springs[q].delivered[m] = MAX(double(rs[q].base_flow), 0.0);
		}
		for (uint32_t s = 0; s < sw.size(); s++) {
			if (sinks[s].cell < 0 || rs[q].id < 0 || sw[s].resurgence != rs[q].id) {
				continue;
			}
			const double lag = MAX(double(sw[s].lag_days), 0.0) / (365.0 / 12.0);
			const int whole = int(Math::floor(lag));
			const double f = lag - whole;
			for (int m = 0; m < 12; m++) {
				const int a = ((m - whole) % 12 + 12) % 12;
				const int b = ((m - whole - 1) % 12 + 12) % 12;
				springs[q].delivered[m] += (1.0 - f) * sinks[s].taken[a] + f * sinks[s].taken[b];
			}
			springs[q].delivered[12] += sinks[s].taken[12]; // over a year the lag moves nothing
		}
	}

	// The change down the drainage from each sink (from the cell below it) and each spring (from its own cell).
	HashMap<int32_t, int> slot;
	LocalVector<double> delta;
	auto add_down = [&](int p_c, const double *p_v, double p_sign) {
		for (int guard = 0; p_c >= 0 && guard < n; guard++) {
			int k;
			if (const int *sp = slot.getptr(p_c)) {
				k = *sp;
			} else {
				k = int(slot.size());
				slot.insert(p_c, k);
				for (int m = 0; m < M; m++) {
					delta.push_back(0.0);
				}
			}
			for (int m = 0; m < M; m++) {
				delta[k * M + m] += p_sign * p_v[m];
			}
			const int r = river_receivers[p_c];
			if (r == p_c) {
				break;
			}
			p_c = r;
		}
	};
	for (const Sink &s : sinks) {
		if (s.cell >= 0 && river_receivers[s.cell] != s.cell) {
			add_down(river_receivers[s.cell], s.taken, -1.0);
		}
	}
	for (const Spring &q : springs) {
		if (q.cell >= 0) {
			add_down(q.cell, q.delivered, 1.0);
		}
	}
	auto flow = [&](int p_c, int p_m) {
		double q = raw_flow(p_c, p_m);
		if (const int *sp = slot.getptr(p_c)) {
			q += delta[*sp * M + p_m];
		}
		return MAX(q, 0.0);
	};

	// Each river's wet runs.
	struct Run {
		int river = -1;
		int a = 0;
		int b = 0;
		int sink = -1; // the swallet it ends in
		int spring = -1; // the resurgence it rises at
		int joins = -1;
		String ends_in;
		int lake = -1;
	};
	LocalVector<Run> runs;
	LocalVector<LocalVector<int>> runs_of;
	runs_of.resize(p_raw.size());
	HashMap<int32_t, int> wet_cell_run; // a cell some run passes through: that run
	for (int r = 0; r < p_raw.size(); r++) {
		const Dictionary d = p_raw[r];
		const PackedInt32Array sc = d["_scell"];
		const int sm = sc.size();
		LocalVector<int> cut;
		LocalVector<uint8_t> wet;
		cut.resize(sm);
		wet.resize(sm);
		for (int k = 0; k < sm; k++) {
			cut[k] = -1;
			wet[k] = flow(sc[k], mi) > QMIN;
		}
		for (uint32_t s = 0; s < sinks.size(); s++) {
			if (sinks[s].river != r) {
				continue;
			}
			cut[sinks[s].point] = int(s);
			// Points after the sink still on its cell are below it: the cell reads its flow above the sink.
			for (int k = sinks[s].point + 1; k < sm && sc[k] == sinks[s].cell; k++) {
				wet[k] = raw_flow(sinks[s].cell, mi) - sinks[s].taken[mi] > QMIN;
			}
		}
		for (int k = 0; k < sm;) {
			if (!wet[k]) {
				k++;
				continue;
			}
			const int a = k;
			while (k < sm && wet[k]) {
				k++;
			}
			const int b = k - 1;
			if (b - a < 1) {
				continue;
			}
			Run run;
			run.river = r;
			run.a = a;
			run.b = b;
			run.sink = b < sm - 1 ? cut[b] : -1;
			for (uint32_t q = 0; q < springs.size(); q++) {
				if (springs[q].cell >= 0 && springs[q].cell == sc[a]) {
					run.spring = int(q);
				}
			}
			runs_of[r].push_back(int(runs.size()));
			runs.push_back(run);
		}
	}
	for (uint32_t i = 0; i < runs.size(); i++) {
		const PackedInt32Array sc = Dictionary(p_raw[runs[i].river])["_scell"];
		for (int k = runs[i].a; k <= runs[i].b; k++) {
			if (!wet_cell_run.has(sc[k])) {
				wet_cell_run.insert(sc[k], int(i));
			}
		}
	}
	// Where each run ends: the raw river's own end (its junction, now on a run of the river it joins, or dry), else the
	// swallet it sinks in, else the bed it dries out in.
	for (Run &run : runs) {
		const Dictionary d = p_raw[run.river];
		const PackedInt32Array sc = d["_scell"];
		if (run.b == sc.size() - 1) {
			const int j = int(d["joins"]);
			if (j >= 0) {
				const PackedInt32Array jc = Dictionary(p_raw[j])["_scell"];
				for (int ri : runs_of[j]) {
					for (int k = runs[ri].a; k <= runs[ri].b && run.joins < 0; k++) {
						if (jc[k] == sc[run.b]) {
							run.joins = ri;
						}
					}
				}
				run.ends_in = run.joins >= 0 ? "river" : "dry";
			} else {
				run.ends_in = d["ends_in"];
				run.lake = d["lake"];
			}
		} else {
			run.ends_in = run.sink >= 0 ? "swallet" : "dry";
		}
	}

	// Rivers from springs that rise off every wet run: down the drainage to the first wet run, else to the water or
	// the edge.
	struct SpringRiver {
		int spring = -1;
		LocalVector<int32_t> cells;
		int joins = -1;
		PackedVector3Array outfall_points; // an outfall: down the fall line from the spring to the run it joins
		bool outfall = false;
	};
	LocalVector<SpringRiver> spring_rivers;
	for (uint32_t q = 0; q < springs.size(); q++) {
		if (springs[q].cell < 0 || springs[q].delivered[mi] <= QMIN) {
			continue;
		}
		if (const int *ri = wet_cell_run.getptr(springs[q].cell)) {
			// A spring beside a river already running (a cave mouth on its valley wall): a short outfall from the
			// pool to the nearest point of the river, when the mouth stands clear of the water.
			const Run &run = runs[*ri];
			const Dictionary d = p_raw[run.river];
			const PackedVector3Array pts = d["points"];
			const PackedFloat32Array ws = d["widths"];
			int best = -1;
			real_t bd = 1e30f;
			for (int k = run.a; k <= run.b; k++) {
				const real_t dd = Vector2(pts[k].x - rs[q].position.x, pts[k].z - rs[q].position.z).length();
				if (dd < bd) {
					bd = dd;
					best = k;
				}
			}
			if (best >= 0 && bd > MAX(real_t(2.0), real_t(0.5f * ws[best]) + real_t(1.0))) {
				SpringRiver sr;
				sr.spring = int(q);
				sr.cells.push_back(springs[q].cell);
				sr.cells.push_back(springs[q].cell);
				sr.joins = *ri;
				sr.outfall = true;
				sr.outfall_points = _outfall_path(rs[q].position, pts, run.a, run.b, ws);
				spring_rivers.push_back(sr);
			}
			continue;
		}
		SpringRiver sr;
		sr.spring = int(q);
		int c = springs[q].cell;
		sr.cells.push_back(c);
		for (int guard = 0; guard < n; guard++) {
			const int r = river_receivers[c];
			if (r == c) {
				break;
			}
			c = r;
			sr.cells.push_back(c);
			if (const int *ri = wet_cell_run.getptr(c)) {
				sr.joins = *ri;
				break;
			}
		}
		if (sr.cells.size() >= 2) {
			spring_rivers.push_back(sr);
		}
	}

	// Out: the runs, then the spring rivers.
	LocalVector<double> mouth_q; // m3/s at each river's mouth, in river_month
	LocalVector<int> joins_of;
	for (const Run &run : runs) {
		const Dictionary d = p_raw[run.river];
		const PackedInt32Array sc = d["_scell"];
		const PackedVector3Array pts = d["points"];
		const PackedFloat32Array areas = d["areas"];
		const int cnt = run.b - run.a + 1;
		PackedVector3Array p2;
		PackedFloat32Array w2, a2;
		p2.resize(cnt);
		w2.resize(cnt);
		a2.resize(cnt);
		for (int k = 0; k < cnt; k++) {
			p2.set(k, pts[run.a + k]);
			a2.set(k, areas[run.a + k]);
			w2.set(k, river_width_coefficient * Math::sqrt(flow(sc[run.a + k], mi)));
		}
		const int mouth = run.joins >= 0 && cnt > 1 ? sc[run.b - 1] : sc[run.b];
		Dictionary o;
		o["points"] = p2;
		o["widths"] = w2;
		o["areas"] = a2;
		o["discharge"] = flow(mouth, mi);
		PackedFloat32Array monthly;
		monthly.resize(12);
		for (int m = 0; m < 12; m++) {
			monthly.set(m, flow(mouth, m));
		}
		o["monthly_discharge"] = monthly;
		o["joins"] = run.joins;
		o["ends_in"] = run.ends_in;
		o["lake"] = run.lake;
		o["from_lake"] = run.a == 0 ? int(d["from_lake"]) : -1;
		o["swallet"] = run.sink >= 0 ? sw[run.sink].id : -1;
		o["resurgence"] = run.spring >= 0 ? rs[run.spring].id : -1;
		if (run.sink >= 0) {
			o["sink_taken"] = sinks[run.sink].taken[mi]; // m3/s into the swallet
		}
		if (run.spring >= 0) {
			o["spring_flow"] = springs[run.spring].delivered[mi]; // m3/s out of the resurgence
			_spring_record(o, springs[run.spring].delivered, rs[run.spring]);
		}
		mouth_q.push_back(flow(mouth, mi));
		joins_of.push_back(run.joins);
		out.push_back(o);
	}
	for (const SpringRiver &sr : spring_rivers) {
		const WorldResurgence &q = rs[sr.spring];
		if (sr.outfall) {
			const double *dl = springs[sr.spring].delivered;
			Dictionary o;
			o["points"] = sr.outfall_points;
			const float w = float(river_width_coefficient * Math::sqrt(dl[mi]));
			PackedFloat32Array ow, oa;
			ow.resize(sr.outfall_points.size());
			oa.resize(sr.outfall_points.size());
			for (int k = 0; k < sr.outfall_points.size(); k++) {
				ow.set(k, w);
				oa.set(k, river_area[sr.cells[0]]);
			}
			o["widths"] = ow;
			o["areas"] = oa;
			o["discharge"] = dl[mi];
			PackedFloat32Array monthly;
			monthly.resize(12);
			for (int m = 0; m < 12; m++) {
				monthly.set(m, dl[m]);
			}
			o["monthly_discharge"] = monthly;
			o["joins"] = sr.joins;
			o["ends_in"] = "river";
			o["lake"] = -1;
			o["from_lake"] = -1;
			o["swallet"] = -1;
			o["resurgence"] = q.id;
			o["spring_flow"] = dl[mi];
			_spring_record(o, dl, q);
			mouth_q.push_back(dl[mi]);
			joins_of.push_back(sr.joins);
			out.push_back(o);
			continue;
		}
		const int m_cnt = int(sr.cells.size());
		std::vector<Vector3> pts(m_cnt);
		pts[0] = q.position;
		for (int k = 1; k < m_cnt; k++) {
			pts[k] = _cell_position(sr.cells[k]);
		}
		for (int pass = 0; pass < 2 && m_cnt > 2; pass++) {
			std::vector<Vector3> tmp = pts;
			for (int k = 1; k < m_cnt - 1; k++) {
				tmp[k] = (pts[k - 1] + pts[k] * 2.0 + pts[k + 1]) * 0.25;
			}
			pts = tmp;
		}
		PackedVector3Array p2;
		PackedFloat32Array w2, a2;
		p2.resize(m_cnt);
		w2.resize(m_cnt);
		a2.resize(m_cnt);
		const int32_t end_body = water_body.size() == uint32_t(n) ? water_body[sr.cells[m_cnt - 1]] : 0;
		for (int k = 0; k < m_cnt; k++) {
			Vector3 p = pts[k];
			if (k > 0) {
				p.y = _ground(p.x, p.z);
				const int32_t b = water_body.size() == uint32_t(n) ? water_body[sr.cells[k]] : 0;
				if (b >= 1) {
					const real_t level = b == 1 ? real_t(result_min) : lake_info[b - 2].level;
					p.y = k == m_cnt - 1 ? level : MAX(p.y, level);
				}
			}
			p2.set(k, p);
			a2.set(k, river_area[sr.cells[k]]);
			w2.set(k, river_width_coefficient * Math::sqrt(flow(sr.cells[k], mi)));
		}
		const int mouth = sr.joins >= 0 ? sr.cells[m_cnt - 2] : sr.cells[m_cnt - 1];
		Dictionary o;
		o["points"] = p2;
		o["widths"] = w2;
		o["areas"] = a2;
		o["discharge"] = flow(mouth, mi);
		PackedFloat32Array monthly;
		monthly.resize(12);
		for (int m = 0; m < 12; m++) {
			monthly.set(m, flow(mouth, m));
		}
		o["monthly_discharge"] = monthly;
		o["joins"] = sr.joins;
		o["ends_in"] = sr.joins >= 0 ? "river" : (end_body == 1 ? "sea" : (end_body >= 2 ? "lake" : "edge"));
		o["lake"] = sr.joins < 0 && end_body >= 2 ? end_body - 2 : -1;
		o["from_lake"] = -1;
		o["swallet"] = -1;
		o["resurgence"] = q.id;
		o["spring_flow"] = springs[sr.spring].delivered[mi];
		_spring_record(o, springs[sr.spring].delivered, q);
		mouth_q.push_back(flow(mouth, mi));
		joins_of.push_back(sr.joins);
		out.push_back(o);
	}
	// Each river's own discharge: at its mouth, less the rivers joining it.
	LocalVector<double> own;
	own.resize(out.size());
	for (int i = 0; i < out.size(); i++) {
		own[i] = mouth_q[i];
	}
	for (int i = 0; i < out.size(); i++) {
		if (joins_of[i] >= 0) {
			own[joins_of[i]] -= mouth_q[i];
		}
	}
	for (int i = 0; i < out.size(); i++) {
		Dictionary o = out[i];
		o["own_discharge"] = MAX(own[i], 0.0);
	}
	return out;
}

// One path per river under p_parent: a PhysXRiver3D when that class exists (curve, widths, its own discharge, and
// mouth_target set to the river it joins), otherwise a Path3D with the widths and discharge as metadata.
Array TerrainGenerator3D::build_river_paths(Node *p_parent, real_t p_min_area) {
	Array nodes;
	ERR_FAIL_NULL_V(p_parent, nodes);
	const Array rivers = get_rivers(p_min_area);
	const bool physx = ClassDB::class_exists("PhysXRiver3D");
	Node3D *parent3d = Object::cast_to<Node3D>(p_parent);
	const Transform3D to_local = parent3d && parent3d->is_inside_tree() ? parent3d->get_global_transform().affine_inverse() : Transform3D();
	for (int r = 0; r < rivers.size(); r++) {
		const Dictionary d = rivers[r];
		const PackedVector3Array pts = d["points"];
		Path3D *path = physx ? Object::cast_to<Path3D>(ClassDB::instantiate("PhysXRiver3D")) : memnew(Path3D);
		ERR_CONTINUE(!path);
		path->set_name(vformat("River%d", r));
		Ref<Curve3D> curve;
		curve.instantiate();
		for (int k = 0; k < pts.size(); k++) {
			curve->add_point(to_local.xform(pts[k]));
		}
		path->set_curve(curve);
		if (physx) {
			path->set("widths", d["widths"]);
			path->set("discharge", d["own_discharge"]);
		} else {
			path->set_meta("widths", d["widths"]);
			path->set_meta("discharge", d["own_discharge"]);
		}
		path->set_meta("joins", d["joins"]);
		p_parent->add_child(path, true);
		if (Engine::get_singleton()->is_editor_hint()) {
			// Saved with the scene being edited.
			path->set_owner(p_parent->get_owner() ? p_parent->get_owner() : p_parent);
		}
		nodes.push_back(path);
	}
	if (physx) {
		for (int r = 0; r < nodes.size(); r++) {
			const Dictionary d = rivers[r];
			const int j = int(d["joins"]);
			Node *a = Object::cast_to<Node>(nodes[r]);
			Node *b = nullptr;
			if (j >= 0) {
				b = Object::cast_to<Node>(nodes[j]);
			} else if (String(d["ends_in"]) == "sea") {
				b = ObjectDB::get_instance<Node>(sea_node);
			} else if (String(d["ends_in"]) == "lake" && int(d["lake"]) < int(lake_nodes.size())) {
				b = ObjectDB::get_instance<Node>(lake_nodes[int(d["lake"])]);
			}
			if (b && a->is_inside_tree() && b->is_inside_tree()) {
				a->set("mouth_target", a->get_path_to(b));
			}
		}
		// Braided reaches (outwash_age): the river feeding a braidplain ends at its head into a river of its own as
		// wide as the plain, whose level the water solves per section from the discharge over the measured bed (so
		// only the threads run wet and the bars stand dry); that one ends into the rest of the river below the foot.
		const Array plains = get_braidplains();
		for (int bi = 0; bi < plains.size(); bi++) {
			const Dictionary bp = plains[bi];
			const PackedVector2Array line = bp["line"];
			const PackedFloat32Array halves = bp["half_widths"];
			if (line.size() < 2) {
				continue;
			}
			const Vector2 head = line[0], foot = line[line.size() - 1];
			const real_t reach = MAX(real_t(halves[0]), real_t(20.0));
			// The feeding river: the one carrying the most water past the head.
			int best = -1, kh = -1;
			real_t best_q = -1.0;
			for (int r = 0; r < rivers.size(); r++) {
				const Dictionary d = rivers[r];
				const PackedVector3Array pts = d["points"];
				for (int k = 0; k < pts.size(); k++) {
					if (Vector2(pts[k].x, pts[k].z).distance_to(head) < reach && real_t(float(d["own_discharge"])) > best_q) {
						best = r;
						kh = k;
						best_q = float(d["own_discharge"]);
						break;
					}
				}
			}
			if (best < 0 || kh < 1) {
				continue;
			}
			const Dictionary d = rivers[best];
			const PackedVector3Array pts = d["points"];
			const PackedFloat32Array ws = d["widths"];
			int kf = -1;
			real_t fd = 1e30f;
			for (int k = kh; k < pts.size(); k++) {
				const real_t dd = Vector2(pts[k].x, pts[k].z).distance_to(foot);
				if (dd < fd) {
					fd = dd;
					kf = k;
				}
			}
			Node *above = Object::cast_to<Node>(nodes[best]);
			Path3D *above_path = Object::cast_to<Path3D>(above);
			const NodePath old_target = above->get("mouth_target");
			Node *old_tgt = old_target.is_empty() ? nullptr : above->get_node_or_null(old_target);
			// Above: cut at the head.
			Ref<Curve3D> ca;
			ca.instantiate();
			PackedFloat32Array wa;
			for (int k = 0; k <= kh; k++) {
				ca->add_point(to_local.xform(pts[k]));
				wa.push_back(k < ws.size() ? ws[k] : ws[ws.size() - 1]);
			}
			above_path->set_curve(ca);
			above->set("widths", wa);
			// The plain.
			Path3D *plain = Object::cast_to<Path3D>(ClassDB::instantiate("PhysXRiver3D"));
			ERR_CONTINUE(!plain);
			plain->set_name(vformat("Braidplain%d", bi));
			Ref<Curve3D> cb;
			cb.instantiate();
			PackedFloat32Array wb;
			for (int k = 0; k < line.size(); k++) {
				const Vector3 p3(line[k].x, 0.0, line[k].y);
				cb->add_point(to_local.xform(Vector3(p3.x, float(get_height(p3)), p3.z)));
				wb.push_back(2.0f * (k < halves.size() ? halves[k] : halves[halves.size() - 1]));
			}
			plain->set_curve(cb);
			plain->set("widths", wb);
			plain->set("discharge", d["own_discharge"]);
			plain->set("snap_to_ground", true);
			bool has_spacing = false;
			plain->get("cross_spacing", &has_spacing);
			if (has_spacing) {
				plain->set("cross_spacing", 2.0); // about 2 m between cross vertices, so the threads resolve
			}
			plain->set_meta("braidplain", bi);
			p_parent->add_child(plain, true);
			nodes.push_back(plain);
			above->set("mouth_target", above->get_path_to(plain));
			// Below: the rest of the river from the foot, into wherever the river ended.
			Node *after = old_tgt;
			if (kf >= 0 && kf + 2 < pts.size()) {
				Path3D *below = Object::cast_to<Path3D>(ClassDB::instantiate("PhysXRiver3D"));
				ERR_CONTINUE(!below);
				below->set_name(vformat("River%dBelowBraid%d", best, bi));
				Ref<Curve3D> cc;
				cc.instantiate();
				PackedFloat32Array wc;
				for (int k = kf; k < pts.size(); k++) {
					cc->add_point(to_local.xform(pts[k]));
					wc.push_back(k < ws.size() ? ws[k] : ws[ws.size() - 1]);
				}
				below->set_curve(cc);
				below->set("widths", wc);
				below->set("discharge", d["own_discharge"]);
				p_parent->add_child(below, true);
				nodes.push_back(below);
				if (old_tgt) {
					below->set("mouth_target", below->get_path_to(old_tgt));
				}
				after = below;
			}
			if (after) {
				plain->set("mouth_target", plain->get_path_to(after));
			}
			// Tributaries of the cut river join the piece their mouth lies on (the water places a mouth along its
			// target's own curve, so one aimed at the upper piece would land past its end).
			for (int t = 0; t < rivers.size(); t++) {
				const Dictionary dt = rivers[t];
				if (int(dt["joins"]) != best || t >= nodes.size()) {
					continue;
				}
				const PackedVector3Array tp = dt["points"];
				if (tp.is_empty()) {
					continue;
				}
				const Vector2 mouth(tp[tp.size() - 1].x, tp[tp.size() - 1].z);
				int km = 0;
				real_t md = 1e30f;
				for (int k = 0; k < pts.size(); k++) {
					const real_t dd = Vector2(pts[k].x, pts[k].z).distance_squared_to(mouth);
					if (dd < md) {
						md = dd;
						km = k;
					}
				}
				Node *tn = Object::cast_to<Node>(nodes[t]);
				Node *to = km <= kh ? above : ((km < kf || after == old_tgt || !after) ? static_cast<Node *>(plain) : after);
				if (tn && to && tn->is_inside_tree() && to->is_inside_tree()) {
					tn->set("mouth_target", tn->get_path_to(to));
				}
			}
			if (Engine::get_singleton()->is_editor_hint()) {
				Node *own = p_parent->get_owner() ? p_parent->get_owner() : p_parent;
				plain->set_owner(own);
				if (after && after != old_tgt) {
					after->set_owner(own);
				}
			}
		}
	}
	// Drawn rivers (TerrainRiver3D): one along each, on its bed, ending in whatever water it reaches.
	for (uint32_t r = 0; r < drawn_rivers.size(); r++) {
		const DrawnRiver &dr = drawn_rivers[r];
		Path3D *path = physx ? Object::cast_to<Path3D>(ClassDB::instantiate("PhysXRiver3D")) : memnew(Path3D);
		ERR_CONTINUE(!path);
		path->set_name(vformat("DrawnRiver%d", r));
		Ref<Curve3D> curve;
		curve.instantiate();
		for (int k = 0; k < dr.points.size(); k++) {
			curve->add_point(to_local.xform(dr.points[k]));
		}
		path->set_curve(curve);
		if (physx) {
			path->set("widths", dr.widths);
			path->set("discharge", dr.discharge);
		} else {
			path->set_meta("widths", dr.widths);
			path->set_meta("discharge", dr.discharge);
		}
		p_parent->add_child(path, true);
		if (physx && is_inside_tree() && path->is_inside_tree()) {
			// Its bed from this ground at full resolution, not the physics shape's cells (base_height_at).
			path->set("base_height_source", path->get_path_to(this));
		}
		if (Engine::get_singleton()->is_editor_hint()) {
			path->set_owner(p_parent->get_owner() ? p_parent->get_owner() : p_parent);
		}
		nodes.push_back(path);
	}
	// Every river measures its bed from this ground (base_height_at), not only the drawn ones: the generated rivers
	// (and their braid reaches) cast rays instead, which found nothing where the heightfield's collision was not
	// built yet (away from the camera, or before the first drawn frame), so after 30 physics ticks they fell back
	// to their given depths and ran over the ground instead of in their cut channels.
	if (physx && is_inside_tree()) {
		for (int i = 0; i < nodes.size(); i++) {
			Node *n = Object::cast_to<Node>(nodes[i]);
			if (n && n->is_inside_tree() && NodePath(n->get("base_height_source")).is_empty()) {
				n->set("base_height_source", n->get_path_to(this));
			}
		}
	}
	return nodes;
}

int TerrainGenerator3D::write_to_terrain() {
	ERR_FAIL_COND_V_MSG(!has_result(), 0, "TerrainGenerator3D: call generate() first.");
	ERR_FAIL_COND_V(!is_inside_tree(), 0);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	TerrainDeformer3D *def = Object::cast_to<TerrainDeformer3D>(get_node_or_null(deformer_path));
	Node *terrain = _get_terrain_node();
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null(ground_mesh_path));
	if (!mesh && def) {
		mesh = Object::cast_to<MeshInstance3D>(def->get_node_or_null(def->get_ground_mesh()));
	}
	// Lift the deformer's brushes first so its base heights are the old ground, then re-apply them on the new one.
	if (def) {
		def->clear();
	}
	TerrainDeformer3D::Grid grid;
	ERR_FAIL_COND_V_MSG(!TerrainDeformer3D::open_grid(terrain, grid), 0, "TerrainGenerator3D: terrain must be a Terrain3D or a CollisionShape3D with a HeightMapShape3D.");
	const Rect2 &rect = result_rect;
	const real_t sp = grid.spacing;
	const real_t tol = sp * 1.0e-3;
	int written = 0;

	if (grid.backend == TerrainDeformer3D::BACKEND_TERRAIN3D) {
		const int rs = grid.region_size;
		const Vector2i c0(int(Math::ceil((rect.position.x - tol) / sp)), int(Math::ceil((rect.position.y - tol) / sp)));
		const Vector2i c1(int(Math::floor((rect.position.x + rect.size.x + tol) / sp)), int(Math::floor((rect.position.y + rect.size.y + tol) / sp)));
		bool added = false;
		for (int rz = _gen_floor_div(c0.y, rs); rz <= _gen_floor_div(c1.y, rs); rz++) {
			for (int rx = _gen_floor_div(c0.x, rs); rx <= _gen_floor_div(c1.x, rs); rx++) {
				const Vector2i loc(rx, rz);
				if (!bool(grid.data->call("has_region", loc))) {
					grid.data->call("add_region_blank", loc, false);
					added = true;
				}
				Object *region = grid.data->call("get_region", loc);
				ERR_CONTINUE(!region);
				Ref<Image> map = region->call("get_height_map");
				ERR_CONTINUE(map.is_null() || map->get_format() != Image::FORMAT_RF || map->get_width() != rs || map->get_height() != rs);
				Vector<uint8_t> bytes = map->get_data();
				float *px = reinterpret_cast<float *>(bytes.ptrw());
				const int x_lo = MAX(c0.x - rx * rs, 0);
				const int x_hi = MIN(c1.x - rx * rs, rs - 1);
				const int z_lo = MAX(c0.y - rz * rs, 0);
				const int z_hi = MIN(c1.y - rz * rs, rs - 1);
				if (x_hi < x_lo || z_hi < z_lo) {
					continue;
				}
				const int w = x_hi - x_lo + 1;
				const int d = z_hi - z_lo + 1;
				LocalVector<float> block;
				block.resize(w * d);
				_fill((rx * rs + x_lo) * sp, (rz * rs + z_lo) * sp, sp, w, d, block.ptr());
				for (int z = 0; z < d; z++) {
					for (int x = 0; x < w; x++) {
						const float hgt = block[z * w + x];
						if (!Math::is_nan(hgt)) {
							px[(z_lo + z) * rs + x_lo + x] = hgt;
							written++;
						}
					}
				}
				map->set_data(rs, rs, false, Image::FORMAT_RF, bytes);
				grid.touched_regions.insert(loc);
			}
		}
		TerrainDeformer3D::commit_grid(grid, nullptr);
		if (added) {
			grid.data->call("update_maps", 3 /* TYPE_MAX */, true, false);
		}
	} else if (grid.backend == TerrainDeformer3D::BACKEND_HEIGHT_MAP) {
		LocalVector<float> block;
		block.resize(grid.width * grid.depth);
		_fill(grid.origin.x, grid.origin.y, sp, grid.width, grid.depth, block.ptr());
		for (int z = 0; z < grid.depth; z++) {
			for (int x = 0; x < grid.width; x++) {
				const real_t wx = grid.origin.x + x * sp;
				const real_t wz = grid.origin.y + z * sp;
				if (wx < rect.position.x - tol || wz < rect.position.y - tol || wx > rect.position.x + rect.size.x + tol || wz > rect.position.y + rect.size.y + tol) {
					continue;
				}
				const float hgt = block[z * grid.width + x];
				if (!Math::is_nan(hgt)) {
					TerrainDeformer3D::grid_set(grid, Vector2i(x, z), hgt);
					written++;
				}
			}
		}
		TerrainDeformer3D::commit_grid(grid, mesh);
	}

	if (def) {
		def->apply();
	}
	last_write_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	emit_signal(SNAME("written"), written);
	return written;
}

int TerrainGenerator3D::bake() {
	if (!generate()) {
		return 0;
	}
	// A Landscape3D reads the generator itself (it rebuilds on "generated"): no ground node to write is not an error.
	const int written = _get_terrain_node() ? write_to_terrain() : 0;
	if (auto_water.is_valid() || (generate_on_ready && water_on_ready && Engine::get_singleton()->is_editor_hint())) {
		_auto_water();
	}
	print_line(vformat("TerrainGenerator3D: %dx%d grid, %d steps in %.0f ms; %d vertices written in %.0f ms.", nx, ny, last_steps, last_generate_msec, written, last_write_msec));
	return written;
}

void TerrainGenerator3D::guide_changed() {
	if (!guide_preview || !is_inside_tree()) {
		return;
	}
	preview_wait = 0.4;
	set_process_internal(true);
}

/* Nesting (docs/ideas/steep-ranges.md, "Fix 4: a nested fine run") */

TerrainGenerator3D *TerrainGenerator3D::_nest_parent_ready() const {
	if (nest_parent.is_empty() || !is_inside_tree()) {
		return nullptr;
	}
	TerrainGenerator3D *p = Object::cast_to<TerrainGenerator3D>(get_node_or_null(nest_parent));
	if (!p || p == this || p->nx < 2 || p->heights.size() != uint32_t(p->nx * p->ny) || p->uplift_field.size() != p->heights.size() || p->drainage.size() != p->heights.size()) {
		return nullptr;
	}
	return p;
}

// The parent's rivers that enter the nest: every parent node outside the rect (within a cell of it) whose steepest
// way down leads inside brings its drainage area in there, as an inflow marker would.
void TerrainGenerator3D::_nest_inflows(const TerrainGenerator3D *p_parent) {
	nest_inflows.clear();
	const TerrainGenerator3D *pp = p_parent;
	const Rect2 r = get_world_rect();
	const Rect2 inner = r.grow(-real_t(cell_size));
	const real_t pc = pp->result_cell;
	const Vector2 o = pp->result_rect.position;
	const int x0 = MAX(int(Math::floor((r.position.x - o.x) / pc)) - 1, 0), x1 = MIN(int(Math::ceil((r.get_end().x - o.x) / pc)) + 1, pp->nx - 1);
	const int z0 = MAX(int(Math::floor((r.position.y - o.y) / pc)) - 1, 0), z1 = MIN(int(Math::ceil((r.get_end().y - o.y) / pc)) + 1, pp->ny - 1);
	static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
	static const int DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			const Vector2 p = o + Vector2(x, z) * pc;
			if (inner.has_point(p)) {
				continue;
			}
			const float h = pp->heights[z * pp->nx + x];
			int best = -1;
			float best_s = 0.0f;
			for (int k = 0; k < 8; k++) {
				const int xx = x + DX[k], zz = z + DZ[k];
				if (xx < 0 || zz < 0 || xx >= pp->nx || zz >= pp->ny) {
					continue;
				}
				const float sl = (h - pp->heights[zz * pp->nx + xx]) / (k < 4 ? 1.0f : float(Math::SQRT2));
				if (sl > best_s) {
					best_s = sl;
					best = k;
				}
			}
			if (best < 0) {
				continue;
			}
			const Vector2 q = o + Vector2(x + DX[best], z + DZ[best]) * pc;
			if (!inner.has_point(q)) {
				continue;
			}
			// Where the river crosses the edge: along the way from p to q, the point just inside the rect.
			const Vector2 d = q - p;
			real_t t = 0.0;
			for (int a = 0; a < 2; a++) {
				if (p[a] < inner.position[a] && d[a] > 0.0) {
					t = MAX(t, (inner.position[a] - p[a]) / d[a]);
				} else if (p[a] > inner.get_end()[a] && d[a] < 0.0) {
					t = MAX(t, (inner.get_end()[a] - p[a]) / d[a]);
				}
			}
			InflowPoint ip;
			ip.position = p + d * CLAMP(t, real_t(0.0), real_t(1.0));
			ip.area = double(pp->drainage[z * pp->nx + x]);
			if (ip.area > 0.0) {
				nest_inflows.push_back(ip);
			}
		}
	}
}

void TerrainGenerator3D::_nest_add(TerrainGenerator3D *p_nest) {
	if (nest_list.find(p_nest) < 0) {
		nest_list.push_back(p_nest);
	}
	p_nest->nest_w_world = p_nest->nest_blend > 0.0 ? p_nest->nest_blend : result_cell * 2.0f;
	_nest_rebake();
}

// The maps baked from this world's ground (sky occlusion, the sun's horizons and their windows) read the nests'
// ground too: baked again when one comes or goes, or the fine valleys sit under the coarse ground's horizon.
void TerrainGenerator3D::_nest_rebake() {
	if (nx < 2 || heights.size() != uint32_t(nx * ny)) {
		return;
	}
	_bake_sky();
	if (is_inside_tree()) {
		_publish_globals();
	}
}

void TerrainGenerator3D::_nest_remove(TerrainGenerator3D *p_nest) {
	const int64_t k = nest_list.find(p_nest);
	if (k >= 0) {
		nest_list.remove_at(k);
	}
}

void TerrainGenerator3D::_nest_detach_all() {
	for (TerrainGenerator3D *nest : nest_list) {
		nest->nest_parent_id = ObjectID();
	}
	nest_list.clear();
}

void TerrainGenerator3D::_nest_notify(bool p_begin) {
	// The parent's readers (Landscape3D's streaming) stop before the nest's grids change, and rebuild after.
	emit_signal(p_begin ? SNAME("changing") : SNAME("generated"));
}

void TerrainGenerator3D::_nest_leave() {
	if (TerrainGenerator3D *p = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(nest_parent_id))) {
		p->_nest_notify(true);
		p->_nest_remove(this);
		p->_nest_rebake();
		p->_nest_notify(false);
	}
	nest_parent_id = ObjectID();
}

void TerrainGenerator3D::set_nest_parent(const NodePath &p_path) {
	if (nest_parent == p_path) {
		return;
	}
	_nest_leave();
	nest_parent = p_path;
}

int TerrainGenerator3D::get_nest_count() const {
	return int(nest_list.size());
}

bool TerrainGenerator3D::is_nested() const {
	return nest_parent_id.is_valid() && ObjectDB::get_instance(nest_parent_id) != nullptr;
}

void TerrainGenerator3D::_brushes(LocalVector<TerrainBrush3D *> &r_out, Node *p_node) const {
	const Node *node = p_node ? p_node : this;
	for (int i = 0; i < node->get_child_count(); i++) {
		Node *c = node->get_child(i);
		if (TerrainBrush3D *b = Object::cast_to<TerrainBrush3D>(c)) {
			if (b->is_enabled() && b->is_inside_tree()) {
				r_out.push_back(b);
			}
		}
		if (Object::cast_to<TerrainGenerator3D>(c)) {
			continue; // another generator's (a nest's) brushes are its own
		}
		_brushes(r_out, c);
	}
}

void TerrainGenerator3D::_drawn_river_nodes(LocalVector<TerrainRiver3D *> &r_out, Node *p_node) const {
	const Node *node = p_node ? p_node : this;
	for (int i = 0; i < node->get_child_count(); i++) {
		Node *c = node->get_child(i);
		if (TerrainRiver3D *r = Object::cast_to<TerrainRiver3D>(c)) {
			if (r->is_enabled() && r->is_inside_tree()) {
				r_out.push_back(r);
			}
		}
		if (Object::cast_to<TerrainGenerator3D>(c)) {
			continue; // a nest's rivers are its own
		}
		_drawn_river_nodes(r_out, c);
	}
}

// Drawn rivers (editor-tools.md F). Down the path, spring to mouth, the bed is the running minimum of the ground less
// the channel depth, falling at least min_slope a metre: what rises across the path is cut through (breaching, Lindsay
// 2016), never filled. Then the steps: the bed is split into runs that each fall fall_height; a run steeper than
// step_slope holds level (a step-pool reach, Montgomery and Buffington 1997) and drops at its head, a fall with a
// plunge pool below it of pool_depth times the drop, easing out over a width and a half. The cut is a plain channel
// (the ground reads it at full resolution) and the grid under it is lowered, the course's own cells to the bed, so
// the water routes along it.
void TerrainGenerator3D::_carve_drawn_rivers(LocalVector<Channel> &r_cut) {
	drawn_rivers.clear();
	drawn_lift.clear();
	LocalVector<TerrainRiver3D *> nodes;
	_drawn_river_nodes(nodes);
	const int n = nx * ny;
	LocalVector<float> pre;
	if (!nodes.is_empty()) {
		pre = heights;
	}
	if (!nodes.is_empty()) {
		// The ground the rivers meet: the generated channels on this touch-up's grid, no drawn river yet (the last
		// touch-up's are dropped), so a course point reads the full-resolution ground with them (_ground).
		channels = channels_generated;
		_bucket_channels();
	}
	for (TerrainRiver3D *rv : nodes) {
		const real_t width = rv->get_width();
		const real_t ds = CLAMP(width * 0.5f, real_t(0.5), MAX(real_t(result_cell * 0.5f), real_t(0.5)));
		const PackedVector2Array course = rv->get_course(ds);
		LocalVector<Vector2> pts;
		LocalVector<real_t> g, s;
		for (int k = 0; k < course.size(); k++) {
			// The lower of the grid and the ground at full resolution: a generated river's channel or the detail can
			// lie below the grid, and a bed held above it left a pit under the river closed by a sill downstream.
			const real_t hg = _sample(heights, course[k].x, course[k].y);
			const real_t hf = _ground(course[k].x, course[k].y);
			const real_t h = Math::is_nan(hf) ? hg : MIN(hg, hf);
			if (Math::is_nan(h)) {
				continue; // off the generated ground
			}
			s.push_back(pts.is_empty() ? real_t(0.0) : s[s.size() - 1] + course[k].distance_to(pts[pts.size() - 1]));
			pts.push_back(course[k]);
			g.push_back(h);
		}
		const int m = int(pts.size());
		if (m < 2) {
			continue;
		}
		const real_t depth = rv->get_depth();
		const real_t ramp = 2.0f * width; // the channel deepens from nothing at the spring
		LocalVector<real_t> dep, breach, bed;
		dep.resize(m);
		breach.resize(m);
		for (int k = 0; k < m; k++) {
			const real_t t = CLAMP(s[k] / ramp, real_t(0.0), real_t(1.0));
			dep[k] = depth * t * t * (3.0f - 2.0f * t);
			const real_t floor_k = g[k] - dep[k];
			breach[k] = k == 0 ? floor_k : MIN(breach[k - 1] - rv->get_min_slope() * (s[k] - s[k - 1]), floor_k);
		}
		bed = breach;
		LocalVector<uint8_t> falls;
		falls.resize(m);
		memset(falls.ptr(), 0, m);
		const real_t fall = rv->get_fall_height();
		const real_t min_slope = rv->get_min_slope();
		const real_t pool_len = 1.5f * width;
		if (fall > 0.0f) {
			int k0 = 0;
			while (k0 < m - 1) {
				int e = k0 + 1;
				while (e < m && breach[e] >= breach[k0] - fall) {
					e++;
				}
				const int last = e - 1;
				const real_t run = s[last] - s[k0];
				if (e < m && run > 0.0f && (breach[k0] - breach[last]) / run > rv->get_step_slope()) {
					// A step-pool run: level at its foot's bed (still under the ground everywhere along it, since the
					// breach falls at least min_slope a metre), the drop at its head.
					for (int k = k0; k <= last; k++) {
						bed[k] = breach[last] + min_slope * (s[last] - s[k]);
					}
					const real_t drop = k0 > 0 ? bed[k0 - 1] - bed[k0] : real_t(0.0);
					if (drop > 0.0f) {
						falls[k0] = 1; // the segment into the run's head is the fall
					}
					for (int k = k0; k <= last && drop > 0.0f; k++) {
						const real_t u = (s[k] - s[k0]) / pool_len;
						if (u >= 1.0f) {
							break;
						}
						bed[k] -= rv->get_pool_depth() * drop * (1.0f - u) * (1.0f - u);
					}
				}
				k0 = MAX(e, k0 + 1);
			}
		}
		Channel ch;
		ch.points = pts;
		ch.bed = bed;
		ch.dep = dep;
		ch.fall = falls;
		ch.half_width = width * 0.5f;
		// The grid: lowered where the channel's cut reaches a node, and the course's own nodes to the bed.
		Rect2 box(pts[0], Vector2());
		for (const Vector2 &p : pts) {
			box.expand_to(p);
		}
		box = box.grow(width + result_cell);
		const int x0 = MAX(int(Math::floor((box.position.x - result_rect.position.x) / result_cell)), 0);
		const int z0 = MAX(int(Math::floor((box.position.y - result_rect.position.y) / result_cell)), 0);
		const int x1 = MIN(int(Math::ceil((box.get_end().x - result_rect.position.x) / result_cell)), nx - 1);
		const int z1 = MIN(int(Math::ceil((box.get_end().y - result_rect.position.y) / result_cell)), ny - 1);
		if (touch_mask.size() != uint32_t(n)) {
			touch_mask.resize(n);
			memset(touch_mask.ptr(), 0, sizeof(float) * n);
		}
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				const int i = z * nx + x;
				const float h = heights[i];
				const float t = _channel_target(ch, Vector2(result_rect.position.x + x * result_cell, result_rect.position.y + z * result_cell), h);
				if (t < h - 0.01f) {
					heights[i] = t;
					touch_mask[i] = 1.0f;
				}
			}
		}
		// Each course node takes the bed of the course point nearest it (the lowest point mapping to it would put the
		// node under the bed upstream of it, and reads between nodes would dip there).
		HashMap<int, Vector2> node_bed; // node: (distance, bed)
		for (int k = 0; k < m; k++) {
			const int x = CLAMP(int(Math::round((pts[k].x - result_rect.position.x) / result_cell)), 0, nx - 1);
			const int z = CLAMP(int(Math::round((pts[k].y - result_rect.position.y) / result_cell)), 0, ny - 1);
			const real_t dd = pts[k].distance_to(Vector2(result_rect.position.x + x * result_cell, result_rect.position.y + z * result_cell));
			Vector2 *e = node_bed.getptr(z * nx + x);
			if (!e || dd < e->x) {
				node_bed[z * nx + x] = Vector2(dd, bed[k]);
			}
		}
		for (const KeyValue<int, Vector2> &kv : node_bed) {
			const int i = kv.key;
			if (float(kv.value.y) < heights[i] - 0.01f) {
				heights[i] = float(kv.value.y);
				touch_mask[i] = 1.0f;
			}
		}
		DrawnRiver d;
		for (int k = 0; k < m; k++) {
			if (k > 0 && falls[k]) {
				// The fall's lip, as the ground has it (_channel_target): the bed holds the upper height to here.
				const real_t len = pts[k].distance_to(pts[k - 1]);
				if (len > FALL_FACE + 0.01f) {
					const Vector2 lip = pts[k - 1].lerp(pts[k], (len - FALL_FACE) / len);
					d.points.push_back(Vector3(lip.x, bed[k - 1], lip.y));
					d.widths.push_back(float(width));
				}
			}
			d.points.push_back(Vector3(pts[k].x, bed[k], pts[k].y));
			d.widths.push_back(float(width));
		}
		d.discharge = rv->get_discharge();
		d.node = rv->get_instance_id();
		drawn_rivers.push_back(d);
		r_cut.push_back(std::move(ch));
	}
	if (!pre.is_empty() && pre.size() == heights.size()) {
		bool any = false;
		drawn_lift.resize(heights.size());
		for (uint32_t i = 0; i < heights.size(); i++) {
			drawn_lift[i] = MAX(pre[i] - heights[i], 0.0f);
			any = any || drawn_lift[i] > 0.0f;
		}
		if (!any) {
			drawn_lift.clear();
		}
	}
}

// Touch-ups: the brushes in tree order on the generated ground, then the water re-solved where they moved it.
// Routing: Priority-Flood+epsilon (Barnes et al. 2014) from the generated outlets gives a surface with no pits; each
// cell keeps its generated receiver where that still runs downhill on it and away from the brushes, else takes the
// steepest descent on it. Lakes: a generated lake the brushes left alone stays as it was; every closed basin within
// two cells of a moved cell (or where a moved lake was) fills to its spill point, as the glacial basins do.
void TerrainGenerator3D::_touch_up() {
	const int n = nx * ny;
	if (n <= 0 || heights_generated.size() != uint32_t(n)) {
		return;
	}
	_wait_ground_readers();
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// A pass with a known area compares the water with the last pass's, to add where it moved (a pond dug, a river
	// turned) to what changed.
	const bool local = last_touch_rect.has_area() && receivers.size() == uint32_t(n) && water_body.size() == uint32_t(n) && channel_area.size() == uint32_t(n);
	LocalVector<int32_t> prev_receivers;
	LocalVector<int32_t> prev_water;
	LocalVector<float> prev_area;
	if (local) {
		prev_receivers = receivers;
		prev_water = water_body;
		prev_area = channel_area;
	}
	heights = heights_generated;
	crest_baked.store(false, std::memory_order_release); // stale until the bake after the pass; storage kept (#437)
	touch_mask.clear();
	touch_flat.clear();
	LocalVector<TerrainBrush3D *> brushes;
	_brushes(brushes);
	sculpt_fine.clear();
	sculpt_nodes.clear();
	for (TerrainBrush3D *b : brushes) {
		const TerrainSculptLayer3D *layer = Object::cast_to<TerrainSculptLayer3D>(b);
		if (!layer || layer->get_offset_image().is_null() || !layer->get_height_map_rect().has_area()) {
			continue;
		}
		SculptFine f;
		f.image = layer->get_offset_image();
		f.rect = layer->get_height_map_rect();
		f.scale = float(layer->get_height_scale());
		if (sculpt_nodes.is_empty()) {
			sculpt_nodes.resize(n);
			memset(sculpt_nodes.ptr(), 0, sizeof(float) * n);
		}
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				sculpt_nodes[z * nx + x] += f.at(result_rect.position.x + x * result_cell, result_rect.position.y + z * result_cell);
			}
		}
		sculpt_fine.push_back(f);
	}
	LocalVector<uint8_t> moved;
	moved.resize(n);
	memset(moved.ptr(), 0, n);
	int count = 0;
	bool any_flat = false;
	if (!brushes.is_empty()) {
		touch_mask.resize(n);
		touch_flat.resize(n);
		memset(touch_mask.ptr(), 0, sizeof(float) * n);
		memset(touch_flat.ptr(), 0, sizeof(float) * n);
		for (TerrainBrush3D *b : brushes) {
			const Vector2 sz = b->get_size();
			if (sz.x <= 0.0 || sz.y <= 0.0) {
				continue;
			}
			const Transform3D xf = b->get_global_transform();
			const Transform3D inv = xf.affine_inverse();
			const Rect2 r = b->get_world_rect();
			const int x0 = MAX(int(Math::floor((r.position.x - result_rect.position.x) / result_cell)), 0);
			const int z0 = MAX(int(Math::floor((r.position.y - result_rect.position.y) / result_cell)), 0);
			const int x1 = MIN(int(Math::ceil((r.position.x + r.size.x - result_rect.position.x) / result_cell)), nx - 1);
			const int z1 = MIN(int(Math::ceil((r.position.y + r.size.y - result_rect.position.y) / result_cell)), ny - 1);
			const TerrainCarveBrush::Mode mode = TerrainCarveBrush::Mode(int(b->get_mode()));
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					float target, mask;
					b->sample_world(xf, inv, result_rect.position.x + x * result_cell, result_rect.position.y + z * result_cell, target, mask);
					if (mask <= 0.0f) {
						continue;
					}
					const int i = z * nx + x;
					const float h = heights[i];
					const float nh = TerrainCarveBrush::blend(mode, h, target, mask);
					if (mode == TerrainCarveBrush::MODE_FLATTEN) {
						touch_flat[i] = MAX(touch_flat[i], mask);
						any_flat = true;
					}
					if (Math::abs(nh - h) > 0.01f) {
						heights[i] = nh;
						touch_mask[i] = MAX(touch_mask[i], mask);
					}
				}
			}
		}
		for (int i = 0; i < n; i++) {
			if (Math::abs(heights[i] - heights_generated[i]) > 0.01f) {
				moved[i] = 1;
				count++;
			}
		}
		if (count == 0) {
			touch_mask.clear();
		}
		if (!any_flat) {
			touch_flat.clear();
		}
	}
	// Drawn rivers cut the ground the brushes left.
	const bool had_drawn = !drawn_rivers.is_empty();
	LocalVector<Channel> drawn_cut;
	_carve_drawn_rivers(drawn_cut);
	if (!drawn_cut.is_empty()) {
		count = 0;
		for (int i = 0; i < n; i++) {
			moved[i] = Math::abs(heights[i] - heights_generated[i]) > 0.01f ? 1 : 0;
			count += moved[i];
		}
	}
	last_touch_cells = count;

	// The channels ride the ground the brushes moved under them.
	channels = channels_generated;
	if (count > 0) {
		for (Channel &ch : channels) {
			for (uint32_t k = 0; k < ch.points.size(); k++) {
				const real_t d = _ground_base(ch.points[k].x, ch.points[k].y) - _sample(heights_generated, ch.points[k].x, ch.points[k].y); // not the drawn rivers' lowering
				if (Math::is_nan(d) || d == 0.0) {
					continue;
				}
				if (k < ch.bed.size()) {
					ch.bed[k] += d;
				}
				if (k < ch.stage.size()) {
					ch.stage[k] += d;
				}
			}
		}
	}
	for (Channel &ch : drawn_cut) {
		channels.push_back(std::move(ch));
	}
	_bucket_channels();

	if (count == 0) {
		receivers = receivers_generated;
		water_body = water_body_generated;
		lake_info = lakes_generated;
		if (channel_area_generated.size() == uint32_t(n)) {
			channel_area = channel_area_generated; // a touch-up that moved cells before had re-routed it
		}
	} else {
		static const int DX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
		static const int DZ[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
		// Within two cells of a moved one.
		LocalVector<uint8_t> near;
		near.resize(n);
		memset(near.ptr(), 0, n);
		for (int z = 0; z < ny; z++) {
			for (int x = 0; x < nx; x++) {
				if (!moved[z * nx + x]) {
					continue;
				}
				for (int zz = MAX(z - 2, 0); zz <= MIN(z + 2, ny - 1); zz++) {
					for (int xx = MAX(x - 2, 0); xx <= MIN(x + 2, nx - 1); xx++) {
						near[zz * nx + xx] = 1;
					}
				}
			}
		}
		// Priority-Flood+epsilon from the generated outlets (map edges, the sea, closed ends).
		LocalVector<float> fill;
		fill = heights;
		LocalVector<uint8_t> closed;
		closed.resize(n);
		memset(closed.ptr(), 0, n);
		typedef std::pair<float, int32_t> Item;
		std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
		for (int i = 0; i < n; i++) {
			if (receivers_generated[i] == i || water_body_generated[i] == 1) {
				closed[i] = 1;
				heap.push(Item(fill[i], i));
			}
		}
		LocalVector<int32_t> order;
		order.reserve(n);
		while (!heap.empty()) {
			const Item it = heap.top();
			heap.pop();
			const int32_t c = it.second;
			order.push_back(c);
			const int x = c % nx, z = c / nx;
			for (int k = 0; k < 8; k++) {
				const int xx = x + DX[k], zz = z + DZ[k];
				if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
					continue;
				}
				const int j = zz * nx + xx;
				if (closed[j]) {
					continue;
				}
				closed[j] = 1;
				if (fill[j] <= fill[c]) {
					fill[j] = std::nextafter(fill[c], std::numeric_limits<float>::infinity());
				}
				heap.push(Item(fill[j], j));
			}
		}
		receivers.resize(n);
		for (int i = 0; i < n; i++) {
			const int32_t r0 = receivers_generated[i];
			if (r0 == i || water_body_generated[i] == 1) {
				receivers[i] = i;
				continue;
			}
			if (!near[i] && fill[r0] < fill[i]) {
				receivers[i] = r0;
				continue;
			}
			const int x = i % nx, z = i / nx;
			int32_t best = i;
			double steep = 0.0;
			for (int k = 0; k < 8; k++) {
				const int xx = x + DX[k], zz = z + DZ[k];
				if (xx < 0 || zz < 0 || xx >= nx || zz >= ny) {
					continue;
				}
				const int j = zz * nx + xx;
				if (fill[j] < fill[i]) {
					const double s = double(fill[i] - fill[j]) / ((DX[k] != 0 && DZ[k] != 0) ? Math::SQRT2 : 1.0);
					if (s > steep) {
						steep = s;
						best = j;
					}
				}
			}
			receivers[i] = best;
		}
		channel_area.resize(n);
		TerrainGeology::d8_area(n, receivers.ptr(), order.ptr(), double(cell_size) * cell_size, channel_area.ptr());

		// Lakes: the generated ones the brushes left alone, then the basins near the moved ground.
		water_body.resize(n);
		lake_info.clear();
		std::vector<uint8_t> taken(n);
		std::vector<uint8_t> want(n, 0);
		LocalVector<uint8_t> hit;
		hit.resize(lakes_generated.size());
		memset(hit.ptr(), 0, hit.size());
		for (int i = 0; i < n; i++) {
			const int32_t b = water_body_generated[i];
			if (b >= 2 && near[i]) {
				hit[b - 2] = 1;
			}
		}
		for (uint32_t k = 0; k < lakes_generated.size(); k++) {
			const LakeInfo &l = lakes_generated[k];
			if (l.dam >= 0 && near[l.dam]) {
				hit[k] = 1;
			}
			if (l.outlet >= 0 && near[l.outlet]) {
				hit[k] = 1;
			}
			for (int32_t c : l.outflow) {
				if (near[c]) {
					hit[k] = 1;
				}
			}
		}
		LocalVector<int32_t> renumber;
		renumber.resize(lakes_generated.size());
		for (uint32_t k = 0; k < lakes_generated.size(); k++) {
			renumber[k] = -1;
			if (!hit[k]) {
				renumber[k] = int32_t(lake_info.size());
				lake_info.push_back(lakes_generated[k]);
			}
		}
		for (int i = 0; i < n; i++) {
			const int32_t b = water_body_generated[i];
			water_body[i] = 0;
			taken[i] = 0;
			if (b == 1) {
				water_body[i] = 1;
				taken[i] = 1;
			} else if (b >= 2 && renumber[b - 2] >= 0) {
				water_body[i] = 2 + renumber[b - 2];
				taken[i] = 1;
			} else if (b >= 2 || near[i]) {
				want[i] = 1;
			}
		}
		const uint32_t kept = lake_info.size();
		// A pond of nine cells is enough for a touch-up (a hollow dug on purpose), lake_min_area at most.
		_basin_lakes(taken, want.data(), MIN(double(lake_min_area), 9.0 * double(cell_size) * cell_size));
		last_touch_lakes = int(lake_info.size() - kept);
	}
	bool water_same = local;
	last_touch_water_same = false;
	if (local) {
		int lo_x = nx, lo_z = ny, hi_x = -1, hi_z = -1;
		for (int i = 0; i < n; i++) {
			const float a0 = prev_area[i], a1 = channel_area[i];
			if (receivers[i] != prev_receivers[i] || water_body[i] != prev_water[i] || Math::abs(a1 - a0) > 0.01f * MAX(a0, a1)) {
				const int x = i % nx, z = i / nx;
				lo_x = MIN(lo_x, x);
				hi_x = MAX(hi_x, x);
				lo_z = MIN(lo_z, z);
				hi_z = MAX(hi_z, z);
			}
		}
		if (hi_x >= 0) {
			water_same = false;
			const Rect2 wr(result_rect.position.x + (lo_x - 2) * result_cell, result_rect.position.y + (lo_z - 2) * result_cell, (hi_x - lo_x + 4) * result_cell, (hi_z - lo_z + 4) * result_cell);
			last_touch_rect = last_touch_rect.merge(wr);
		}
		last_touch_water_same = water_same && count == 0 && !had_drawn && drawn_rivers.is_empty();
		// The cells round a moved node read it (bicubic): a cell and a half more.
		last_touch_rect = last_touch_rect.grow(result_cell * 1.5f);
	}
	// Each stage's time, for the editor's preview bench (get_last_touch_up_stages).
	touch_stages.clear();
	uint64_t ts = OS::get_singleton()->get_ticks_usec();
	auto stage = [&](const char *p_name) {
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		touch_stages[p_name] = double(now - ts) / 1000.0;
		ts = now;
	};
	touch_stages["brushes and water"] = double(ts - t0) / 1000.0;
	_route_rivers();
	stage("rivers");
	_cut_tails();
	stage("tails");
	// The falls' lips, gorges and pools follow the rivers' cells: kept when the water stayed as it was and no river
	// runs through the touched area (its heights are all they read that changed).
	bool lips_same = local && last_touch_water_same && river_area.size() == uint32_t(nx * ny);
	if (lips_same) {
		const real_t min_area = MAX(real_t(1.0e5), result_cell * result_cell);
		const int x0 = CLAMP(int(Math::floor((last_touch_rect.position.x - result_rect.position.x) / result_cell)) - 1, 0, nx - 1);
		const int z0 = CLAMP(int(Math::floor((last_touch_rect.position.y - result_rect.position.y) / result_cell)) - 1, 0, ny - 1);
		const int x1 = CLAMP(int(Math::ceil((last_touch_rect.get_end().x - result_rect.position.x) / result_cell)) + 1, 0, nx - 1);
		const int z1 = CLAMP(int(Math::ceil((last_touch_rect.get_end().y - result_rect.position.y) / result_cell)) + 1, 0, ny - 1);
		for (int z = z0; z <= z1 && lips_same; z++) {
			for (int x = x0; x <= x1; x++) {
				if (river_area[z * nx + x] >= min_area) {
					lips_same = false;
					break;
				}
			}
		}
	}
	if (!lips_same) {
		_bake_lips(local && last_touch_water_same);
	}
	stage("lips");
	_bake_detail_keep();
	stage("detail keep");
	if (local) {
		_bake_spray(last_touch_rect, water_same);
	} else {
		_bake_spray();
	}
	stage("spray");
	_publish_globals();
	stage("globals");
	_bake_sky();
	stage("sky");
	_publish_globals();
	stage("globals again");
	last_touch_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	print_verbose(vformat("TerrainGenerator3D: touch-ups moved %d cells, %d new lakes, in %.0f ms.", count, last_touch_lakes, last_touch_msec));
}

bool TerrainGenerator3D::apply_touch_ups() {
	if (nx <= 0 || heights_generated.size() != uint32_t(nx * ny)) {
		return false;
	}
	// What changed: the brushes' and strokes' areas since the last pass, or everything when not known (a script's
	// call, a brush added or removed without an area). _touch_up adds the water that moved.
	last_touch_rect = touch_all ? Rect2() : touch_pending;
	touch_pending = Rect2();
	touch_all = false;
	touching_up = true;
	_result_changed();
	emit_signal(SNAME("changing"));
	holes.clear(); // After those who read them on workers have stopped.
	_touch_up();
	_bake_crest_weight();
	_result_changed();
	emit_signal(SNAME("generated"));
	touching_up = false;
	if (auto_water.is_valid() && !last_touch_water_same) {
		_auto_water(); // the lakes and rivers re-solved round the touch-ups
	}
	return true;
}

void TerrainGenerator3D::touch_up_changed(const Rect2 &p_area) {
	if (!is_inside_tree() || heights_generated.is_empty()) {
		return;
	}
	if (!p_area.has_area()) {
		touch_all = true;
	} else {
		touch_pending = touch_pending.has_area() ? touch_pending.merge(p_area) : p_area;
	}
	touch_wait = 0.4;
	set_process_internal(true);
}

int TerrainGenerator3D::preview() {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const real_t keep = cell_size;
	cell_size = keep * guide_preview_scale;
	int written = 0;
	if (generate()) {
		written = write_to_terrain();
	}
	cell_size = keep;
	last_preview_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	print_verbose(vformat("TerrainGenerator3D: preview at %.0f m cells in %.0f ms.", double(keep * guide_preview_scale), last_preview_msec));
	return written;
}

// generate_on_ready: the ground of a saved scene, when nothing has generated it yet.
void TerrainGenerator3D::_auto_generate() {
	if (!generate_on_ready || !is_inside_tree() || has_result()) {
		return;
	}
	if (WorldProgress::is_busy()) {
		WorldProgress::call_soon(callable_mp(this, &TerrainGenerator3D::_auto_generate)); // after the long step drawing
		return;
	}
	if (!generate()) {
		return;
	}
	if (_get_terrain_node()) {
		write_to_terrain();
	}
	_auto_water();
}

// water_on_ready: the sea, lakes and rivers of the auto-generated ground, in one internal holder that is never saved
// (its children are owned by it), replaced on each auto generation.
void TerrainGenerator3D::_auto_water() {
	if (Node *old = Object::cast_to<Node>(ObjectDB::get_instance(auto_water))) {
		old->queue_free();
		if (old->get_parent()) {
			old->get_parent()->remove_child(old);
		}
	}
	auto_water = ObjectID();
	if (!water_on_ready || !has_result() || !is_inside_tree()) {
		return;
	}
	Node3D *holder = memnew(Node3D);
	holder->set_name("GeneratedWater");
	add_child(holder, false, INTERNAL_MODE_BACK);
	holder->set_global_transform(Transform3D());
	auto_water = holder->get_instance_id();
	const Array waters = build_water(holder);
	for (int i = 0; i < waters.size(); i++) {
		Node *w = Object::cast_to<Node>(waters[i]);
		if (w && String(w->get_name()).begins_with("Sea") && w->has_method(SNAME("set_terrain_source"))) {
			w->call(SNAME("set_terrain_source"), w->get_path_to(this)); // no sea through terrain holes
		}
	}
	build_river_paths(holder, water_river_min_area);
}

// The karst changed (WorldCaves.karst_changed): the auto water's rivers are laid again, once per frame at most.
void TerrainGenerator3D::_on_karst_changed(const Rect2 &p_rect) {
	if (!auto_water.is_valid() || !has_result() || karst_rebuild_queued) {
		return;
	}
	const Rect2 mine(result_rect.position, Vector2(real_t(MAX(nx - 1, 0)), real_t(MAX(ny - 1, 0))) * result_cell);
	if (!mine.intersects(p_rect, true)) {
		return;
	}
	karst_rebuild_queued = true;
	callable_mp(this, &TerrainGenerator3D::_karst_rebuild).call_deferred();
}

void TerrainGenerator3D::_karst_rebuild() {
	karst_rebuild_queued = false;
	if (auto_water.is_valid() && has_result() && is_inside_tree()) {
		_auto_water();
	}
}

void TerrainGenerator3D::set_generate_on_ready(bool p_enable) {
	generate_on_ready = p_enable;
}

void TerrainGenerator3D::set_sea_level(real_t p_value) {
	if (sea_level == p_value) {
		return;
	}
	sea_level = p_value;
	_knob_changed();
}

void TerrainGenerator3D::set_river_runoff(real_t p_value) {
	p_value = MAX(p_value, real_t(0.0));
	if (river_runoff == p_value) {
		return;
	}
	river_runoff = p_value;
	_knob_changed();
}

void TerrainGenerator3D::set_river_month(int p_month) {
	p_month = CLAMP(p_month, -1, 11);
	if (river_month == p_month) {
		return;
	}
	river_month = p_month;
	_knob_changed();
}

// sea_level, river_runoff or river_month changed after the auto generation built its water: the ground is generated
// again (the coast follows the sea level, the channels are cut to the flows) and its water rebuilt, once per frame at
// most however many knobs moved. Water a scene built by hand (build_water) is left to it.
void TerrainGenerator3D::_knob_changed() {
	if (knob_regenerate_queued || !auto_water.is_valid() || !has_result() || !is_inside_tree()) {
		return;
	}
	knob_regenerate_queued = true;
	callable_mp(this, &TerrainGenerator3D::_knob_regenerate).call_deferred();
}

void TerrainGenerator3D::_knob_regenerate() {
	if (WorldProgress::is_busy()) {
		WorldProgress::call_soon(callable_mp(this, &TerrainGenerator3D::_knob_regenerate)); // after the long step drawing
		return;
	}
	knob_regenerate_queued = false;
	if (!auto_water.is_valid() || !is_inside_tree() || !generate()) {
		return;
	}
	if (_get_terrain_node()) {
		write_to_terrain();
	}
	_auto_water();
}

void TerrainGenerator3D::set_water_on_ready(bool p_enable) {
	if (water_on_ready == p_enable) {
		return;
	}
	water_on_ready = p_enable;
	if (!water_on_ready && auto_water.is_valid()) {
		_auto_water(); // removes it
	}
}

Callable TerrainGenerator3D::get_bake_button() {
	return callable_mp(this, &TerrainGenerator3D::bake);
}

PackedStringArray TerrainGenerator3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	// A Landscape3D drawing this generator (its source) needs no terrain node.
	bool drawn = false;
	List<Connection> readers;
	get_signal_connection_list(SNAME("generated"), &readers);
	for (const Connection &c : readers) {
		const Object *o = c.callable.get_object();
		drawn = drawn || (o && o->is_class("Landscape3D"));
	}
	if (is_inside_tree() && !drawn && !_get_terrain_node()) {
		warnings.push_back(RTR("Set terrain to a Terrain3D or a CollisionShape3D with a HeightMapShape3D (or set a deformer that has one), or draw it with a Landscape3D whose source is this generator."));
	}
	if (detail_enabled && detail_octaves > 0 && is_inside_tree()) {
		TerrainDeformer3D::Grid grid;
		const real_t smallest = detail_wavelength / TerrainDMath::pow(real_t(2.0), real_t(detail_octaves - 1));
		if (TerrainDeformer3D::open_grid(_get_terrain_node(), grid) && smallest < grid.spacing * 4.0) {
			warnings.push_back(vformat(RTR("The smallest detail wavelength (%.1f m) is under 4 terrain vertices (%.1f m): it will alias into spikes. Use fewer detail octaves or a longer wavelength."), smallest, grid.spacing * 4.0));
		}
	}
	if (size.x > 0.0 && size.y > 0.0 && (size.x / cell_size) * (size.y / cell_size) > 4.2e6) {
		warnings.push_back(RTR("More than 2048 x 2048 cells: generation takes minutes. Raise cell_size; finer detail is a later stage."));
	}
	return warnings;
}

// The climate at the equilibrium line of 70 glaciers (Ohmura, Kasser and Funk 1992): annual precipitation P (mm w.e.)
// against the mean June to August free-air temperature T (C) at the ELA, P = 645 + 296 T + 9 T^2 (standard error
// 200 mm). Solved for T at the recipe's precipitation, then the height where the recipe's summer reaches it.
real_t TerrainGenerator3D::get_climate_ela() const {
	if (climate_recipe.is_null()) {
		return NAN;
	}
	const TerrainClimate::Params &p = climate_recipe->get_params();
	const double pr = MAX(double(p.precipitation), 1.0);
	const double t_ela = (-296.0 + Math::sqrt(296.0 * 296.0 - 4.0 * 9.0 * (645.0 - pr))) / (2.0 * 9.0);
	// June, July and August on the recipe's harmonic, and their mean lapse rate.
	double t0 = 0.0, lapse = 0.0;
	for (int m = 5; m <= 7; m++) {
		t0 += TerrainClimate::month_value(p.temperature_january, p.temperature_july, m) / 3.0;
		lapse += TerrainClimate::month_value(p.lapse_rate_january, p.lapse_rate_july, m) / 3.0;
	}
	return real_t(p.reference_height + (t0 - t_ela) * 1000.0 / MAX(lapse, 0.1));
}

Dictionary TerrainGenerator3D::get_world_cache_stats() {
	Dictionary d;
	d["loaded"] = int64_t(WorldCache::get_loaded());
	d["stored"] = int64_t(WorldCache::get_stored());
	d["evicted"] = int64_t(WorldCache::get_evicted());
	d["budget_mb"] = int64_t(WorldCache::get_budget() / (1024 * 1024));
	d["code"] = WorldCache::get_code_key();
	d["stages"] = WorldCache::get_stage_report();
	return d;
}

real_t TerrainGenerator3D::get_glacial_ela_used() const {
	if (glacial_ela_from_climate) {
		const real_t e = get_climate_ela();
		if (!Math::is_nan(e)) {
			return e - glacial_ela_depression;
		}
	}
	return glacial_ela;
}

void TerrainGenerator3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_size", "size"), &TerrainGenerator3D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &TerrainGenerator3D::get_size);
	ClassDB::bind_method(D_METHOD("set_cell_size", "cell_size"), &TerrainGenerator3D::set_cell_size);
	ClassDB::bind_method(D_METHOD("get_cell_size"), &TerrainGenerator3D::get_cell_size);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &TerrainGenerator3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &TerrainGenerator3D::get_seed);

	ClassDB::bind_method(D_METHOD("set_uplift", "uplift"), &TerrainGenerator3D::set_uplift);
	ClassDB::bind_method(D_METHOD("get_uplift"), &TerrainGenerator3D::get_uplift);
	ClassDB::bind_method(D_METHOD("set_base_uplift", "strength"), &TerrainGenerator3D::set_base_uplift);
	ClassDB::bind_method(D_METHOD("get_base_uplift"), &TerrainGenerator3D::get_base_uplift);
	ClassDB::bind_method(D_METHOD("set_uplift_map", "map"), &TerrainGenerator3D::set_uplift_map);
	ClassDB::bind_method(D_METHOD("get_uplift_map"), &TerrainGenerator3D::get_uplift_map);
	ClassDB::bind_method(D_METHOD("set_ranges", "ranges"), &TerrainGenerator3D::set_ranges);
	ClassDB::bind_method(D_METHOD("get_ranges"), &TerrainGenerator3D::get_ranges);
	ClassDB::bind_method(D_METHOD("set_range_width", "width"), &TerrainGenerator3D::set_range_width);
	ClassDB::bind_method(D_METHOD("get_range_width"), &TerrainGenerator3D::get_range_width);
	ClassDB::bind_method(D_METHOD("set_uplift_noise", "noise"), &TerrainGenerator3D::set_uplift_noise);
	ClassDB::bind_method(D_METHOD("get_uplift_noise"), &TerrainGenerator3D::get_uplift_noise);
	ClassDB::bind_method(D_METHOD("set_uplift_noise_strength", "strength"), &TerrainGenerator3D::set_uplift_noise_strength);
	ClassDB::bind_method(D_METHOD("get_uplift_noise_strength"), &TerrainGenerator3D::get_uplift_noise_strength);

	ClassDB::bind_method(D_METHOD("set_erodibility", "erodibility"), &TerrainGenerator3D::set_erodibility);
	ClassDB::bind_method(D_METHOD("get_erodibility"), &TerrainGenerator3D::get_erodibility);
	ClassDB::bind_method(D_METHOD("set_area_exponent", "exponent"), &TerrainGenerator3D::set_area_exponent);
	ClassDB::bind_method(D_METHOD("get_area_exponent"), &TerrainGenerator3D::get_area_exponent);
	ClassDB::bind_method(D_METHOD("set_hillslope_diffusion", "diffusion"), &TerrainGenerator3D::set_hillslope_diffusion);
	ClassDB::bind_method(D_METHOD("get_hillslope_diffusion"), &TerrainGenerator3D::get_hillslope_diffusion);
	ClassDB::bind_method(D_METHOD("set_deposition", "deposition"), &TerrainGenerator3D::set_deposition);
	ClassDB::bind_method(D_METHOD("get_deposition"), &TerrainGenerator3D::get_deposition);
	ClassDB::bind_method(D_METHOD("set_critical_slope", "degrees"), &TerrainGenerator3D::set_critical_slope);
	ClassDB::bind_method(D_METHOD("get_critical_slope"), &TerrainGenerator3D::get_critical_slope);
	ClassDB::bind_method(D_METHOD("set_flow_exponent", "exponent"), &TerrainGenerator3D::set_flow_exponent);
	ClassDB::bind_method(D_METHOD("get_flow_exponent"), &TerrainGenerator3D::get_flow_exponent);
	ClassDB::bind_method(D_METHOD("set_time_step", "years"), &TerrainGenerator3D::set_time_step);
	ClassDB::bind_method(D_METHOD("get_time_step"), &TerrainGenerator3D::get_time_step);
	ClassDB::bind_method(D_METHOD("set_steps", "steps"), &TerrainGenerator3D::set_steps);
	ClassDB::bind_method(D_METHOD("get_steps"), &TerrainGenerator3D::get_steps);
	ClassDB::bind_method(D_METHOD("set_coarse_levels", "levels"), &TerrainGenerator3D::set_coarse_levels);
	ClassDB::bind_method(D_METHOD("get_coarse_levels"), &TerrainGenerator3D::get_coarse_levels);
	ClassDB::bind_method(D_METHOD("set_refine_steps", "steps"), &TerrainGenerator3D::set_refine_steps);
	ClassDB::bind_method(D_METHOD("get_refine_steps"), &TerrainGenerator3D::get_refine_steps);
	ClassDB::bind_method(D_METHOD("get_last_coarse_levels"), &TerrainGenerator3D::get_last_coarse_levels);
	ClassDB::bind_method(D_METHOD("set_initial_roughness", "metres"), &TerrainGenerator3D::set_initial_roughness);
	ClassDB::bind_method(D_METHOD("get_initial_roughness"), &TerrainGenerator3D::get_initial_roughness);
	ClassDB::bind_method(D_METHOD("set_outlet_edges", "edges"), &TerrainGenerator3D::set_outlet_edges);
	ClassDB::bind_method(D_METHOD("get_outlet_edges"), &TerrainGenerator3D::get_outlet_edges);
	ClassDB::bind_method(D_METHOD("set_sea_level", "height"), &TerrainGenerator3D::set_sea_level);
	ClassDB::bind_method(D_METHOD("get_sea_level"), &TerrainGenerator3D::get_sea_level);
	ClassDB::bind_method(D_METHOD("set_height_offset", "offset"), &TerrainGenerator3D::set_height_offset);
	ClassDB::bind_method(D_METHOD("get_height_offset"), &TerrainGenerator3D::get_height_offset);
	ClassDB::bind_method(D_METHOD("set_max_height", "height"), &TerrainGenerator3D::set_max_height);
	ClassDB::bind_method(D_METHOD("get_max_height"), &TerrainGenerator3D::get_max_height);
	ClassDB::bind_method(D_METHOD("set_base_height_map", "path"), &TerrainGenerator3D::set_base_height_map);
	ClassDB::bind_method(D_METHOD("get_base_height_map"), &TerrainGenerator3D::get_base_height_map);
	ClassDB::bind_method(D_METHOD("set_base_height_range", "range"), &TerrainGenerator3D::set_base_height_range);
	ClassDB::bind_method(D_METHOD("get_base_height_range"), &TerrainGenerator3D::get_base_height_range);
	ClassDB::bind_method(D_METHOD("get_base_height_error"), &TerrainGenerator3D::get_base_height_error);

	ClassDB::bind_method(D_METHOD("set_detail_enabled", "enabled"), &TerrainGenerator3D::set_detail_enabled);
	ClassDB::bind_method(D_METHOD("is_detail_enabled"), &TerrainGenerator3D::is_detail_enabled);
	ClassDB::bind_method(D_METHOD("set_detail_wavelength", "metres"), &TerrainGenerator3D::set_detail_wavelength);
	ClassDB::bind_method(D_METHOD("get_detail_wavelength"), &TerrainGenerator3D::get_detail_wavelength);
	ClassDB::bind_method(D_METHOD("set_detail_octaves", "octaves"), &TerrainGenerator3D::set_detail_octaves);
	ClassDB::bind_method(D_METHOD("get_detail_octaves"), &TerrainGenerator3D::get_detail_octaves);
	ClassDB::bind_method(D_METHOD("set_detail_depth", "depth"), &TerrainGenerator3D::set_detail_depth);
	ClassDB::bind_method(D_METHOD("get_detail_depth"), &TerrainGenerator3D::get_detail_depth);
	ClassDB::bind_method(D_METHOD("set_detail_reach", "reach"), &TerrainGenerator3D::set_detail_reach);
	ClassDB::bind_method(D_METHOD("get_detail_reach"), &TerrainGenerator3D::get_detail_reach);
	ClassDB::bind_method(D_METHOD("set_detail_gully_weight", "weight"), &TerrainGenerator3D::set_detail_gully_weight);
	ClassDB::bind_method(D_METHOD("get_detail_gully_weight"), &TerrainGenerator3D::get_detail_gully_weight);
	ClassDB::bind_method(D_METHOD("set_detail_crest", "amount"), &TerrainGenerator3D::set_detail_crest);
	ClassDB::bind_method(D_METHOD("get_detail_crest"), &TerrainGenerator3D::get_detail_crest);
	ClassDB::bind_method(D_METHOD("set_detail_assumed_slope", "slope"), &TerrainGenerator3D::set_detail_assumed_slope);
	ClassDB::bind_method(D_METHOD("get_detail_assumed_slope"), &TerrainGenerator3D::get_detail_assumed_slope);

	ClassDB::bind_method(D_METHOD("set_terrain", "path"), &TerrainGenerator3D::set_terrain);
	ClassDB::bind_method(D_METHOD("get_terrain"), &TerrainGenerator3D::get_terrain);
	ClassDB::bind_method(D_METHOD("set_deformer", "path"), &TerrainGenerator3D::set_deformer);
	ClassDB::bind_method(D_METHOD("get_deformer"), &TerrainGenerator3D::get_deformer);
	ClassDB::bind_method(D_METHOD("set_ground_mesh", "path"), &TerrainGenerator3D::set_ground_mesh);
	ClassDB::bind_method(D_METHOD("get_ground_mesh"), &TerrainGenerator3D::get_ground_mesh);

	ClassDB::bind_method(D_METHOD("get_world_rect"), &TerrainGenerator3D::get_world_rect);
	ClassDB::bind_method(D_METHOD("get_grid_size"), &TerrainGenerator3D::get_grid_size);
	ClassDB::bind_method(D_METHOD("generate"), &TerrainGenerator3D::generate);
	ClassDB::bind_method(D_METHOD("write_to_terrain"), &TerrainGenerator3D::write_to_terrain);
	ClassDB::bind_method(D_METHOD("bake"), &TerrainGenerator3D::bake);
	ClassDB::bind_method(D_METHOD("has_result"), &TerrainGenerator3D::has_result);
	ClassDB::bind_method(D_METHOD("clear_result"), &TerrainGenerator3D::clear_result);
	ClassDB::bind_method(D_METHOD("get_height", "global_position"), &TerrainGenerator3D::_get_height_bind);
	ClassDB::bind_method(D_METHOD("base_height_at", "xz"), &TerrainGenerator3D::base_height_at);
	ClassDB::bind_method(D_METHOD("get_base_height", "global_position"), &TerrainGenerator3D::get_base_height);
	ClassDB::bind_method(D_METHOD("sample_heights", "origin", "spacing", "size"), &TerrainGenerator3D::sample_heights);
	ClassDB::bind_method(D_METHOD("get_tile_flow", "global_position"), &TerrainGenerator3D::get_tile_flow);
	ClassDB::bind_method(D_METHOD("get_tile_deposit", "global_position"), &TerrainGenerator3D::get_tile_deposit);
	ClassDB::bind_method(D_METHOD("get_gully_at", "global_position", "normal_y"), &TerrainGenerator3D::get_gully_at);
	ClassDB::bind_method(D_METHOD("get_last_tile_erosion_msec"), &TerrainGenerator3D::get_last_tile_erosion_msec);
	ClassDB::bind_method(D_METHOD("is_tile_erosion_lazy"), &TerrainGenerator3D::is_tile_erosion_lazy);
	ClassDB::bind_method(D_METHOD("begin_far_reads"), &TerrainGenerator3D::begin_far_reads);
	ClassDB::bind_method(D_METHOD("set_sun_shadow_window", "enable"), &TerrainGenerator3D::set_sun_shadow_window);
	ClassDB::bind_method(D_METHOD("is_sun_shadow_window"), &TerrainGenerator3D::is_sun_shadow_window);
	ClassDB::bind_method(D_METHOD("update_sun_focus", "focus", "wait"), &TerrainGenerator3D::update_sun_focus, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("end_far_reads"), &TerrainGenerator3D::end_far_reads);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_on_demand_side", "nodes"), &TerrainGenerator3D::set_tile_erosion_on_demand_side);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_on_demand_side"), &TerrainGenerator3D::get_tile_erosion_on_demand_side);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_enabled", "enable"), &TerrainGenerator3D::set_tile_erosion_enabled);
	ClassDB::bind_method(D_METHOD("is_tile_erosion_enabled"), &TerrainGenerator3D::is_tile_erosion_enabled);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_spacing", "spacing"), &TerrainGenerator3D::set_tile_erosion_spacing);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_spacing"), &TerrainGenerator3D::get_tile_erosion_spacing);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_tile_size", "size"), &TerrainGenerator3D::set_tile_erosion_tile_size);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_tile_size"), &TerrainGenerator3D::get_tile_erosion_tile_size);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_apron", "apron"), &TerrainGenerator3D::set_tile_erosion_apron);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_apron"), &TerrainGenerator3D::get_tile_erosion_apron);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_droplets", "droplets"), &TerrainGenerator3D::set_tile_erosion_droplets);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_droplets"), &TerrainGenerator3D::get_tile_erosion_droplets);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_max_depth", "depth"), &TerrainGenerator3D::set_tile_erosion_max_depth);
	ClassDB::bind_method(D_METHOD("set_gully_incision", "scale"), &TerrainGenerator3D::set_gully_incision);
	ClassDB::bind_method(D_METHOD("get_gully_incision"), &TerrainGenerator3D::get_gully_incision);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_max_depth"), &TerrainGenerator3D::get_tile_erosion_max_depth);
	ClassDB::bind_method(D_METHOD("set_tile_erosion_rock_hardness", "hardness"), &TerrainGenerator3D::set_tile_erosion_rock_hardness);
	ClassDB::bind_method(D_METHOD("get_tile_erosion_rock_hardness"), &TerrainGenerator3D::get_tile_erosion_rock_hardness);
	ClassDB::bind_method(D_METHOD("get_soil_depth", "global_position"), &TerrainGenerator3D::get_soil_depth);
	ClassDB::bind_method(D_METHOD("get_rock_exposure", "global_position"), &TerrainGenerator3D::get_rock_exposure);
	ClassDB::bind_method(D_METHOD("get_talus", "global_position"), &TerrainGenerator3D::get_talus);
	ClassDB::bind_method(D_METHOD("get_scree_sorting", "global_position"), &TerrainGenerator3D::get_scree_sorting);
	ClassDB::bind_method(D_METHOD("get_geology_at", "global_position"), &TerrainGenerator3D::get_geology_at);
	ClassDB::bind_method(D_METHOD("get_material_geology_at", "global_position"), &TerrainGenerator3D::get_material_geology_at);
	ClassDB::bind_method(D_METHOD("set_cliff_ledge_spacing", "value"), &TerrainGenerator3D::set_cliff_ledge_spacing);
	ClassDB::bind_method(D_METHOD("get_ledge_lips", "rect", "step"), &TerrainGenerator3D::get_ledge_lips_bind);
	ClassDB::bind_method(D_METHOD("get_cliff_ledge_spacing"), &TerrainGenerator3D::get_cliff_ledge_spacing);
	ClassDB::bind_method(D_METHOD("set_cliff_ledge_strength", "value"), &TerrainGenerator3D::set_cliff_ledge_strength);
	ClassDB::bind_method(D_METHOD("get_cliff_ledge_strength"), &TerrainGenerator3D::get_cliff_ledge_strength);
	ClassDB::bind_method(D_METHOD("set_cliff_ledge_armour", "value"), &TerrainGenerator3D::set_cliff_ledge_armour);
	ClassDB::bind_method(D_METHOD("get_cliff_ledge_armour"), &TerrainGenerator3D::get_cliff_ledge_armour);
	ClassDB::bind_method(D_METHOD("set_glacial_enabled", "value"), &TerrainGenerator3D::set_glacial_enabled);
	ClassDB::bind_method(D_METHOD("is_glacial_enabled"), &TerrainGenerator3D::is_glacial_enabled);
	ClassDB::bind_method(D_METHOD("set_glacial_ela", "value"), &TerrainGenerator3D::set_glacial_ela);
	ClassDB::bind_method(D_METHOD("get_glacial_ela"), &TerrainGenerator3D::get_glacial_ela);
	ClassDB::bind_method(D_METHOD("set_glacial_ela_from_climate", "value"), &TerrainGenerator3D::set_glacial_ela_from_climate);
	ClassDB::bind_method(D_METHOD("get_glacial_ela_from_climate"), &TerrainGenerator3D::get_glacial_ela_from_climate);
	ClassDB::bind_method(D_METHOD("set_glacial_ela_depression", "value"), &TerrainGenerator3D::set_glacial_ela_depression);
	ClassDB::bind_method(D_METHOD("get_glacial_ela_depression"), &TerrainGenerator3D::get_glacial_ela_depression);
	ClassDB::bind_method(D_METHOD("get_climate_ela"), &TerrainGenerator3D::get_climate_ela);
	ClassDB::bind_method(D_METHOD("get_glacial_ela_used"), &TerrainGenerator3D::get_glacial_ela_used);
	ClassDB::bind_static_method("TerrainGenerator3D", D_METHOD("get_world_cache_stats"), &TerrainGenerator3D::get_world_cache_stats);
	ClassDB::bind_method(D_METHOD("set_glacial_share", "value"), &TerrainGenerator3D::set_glacial_share);
	ClassDB::bind_method(D_METHOD("get_glacial_share"), &TerrainGenerator3D::get_glacial_share);
	ClassDB::bind_method(D_METHOD("set_glacial_final", "value"), &TerrainGenerator3D::set_glacial_final);
	ClassDB::bind_method(D_METHOD("get_glacial_final"), &TerrainGenerator3D::get_glacial_final);
	ClassDB::bind_method(D_METHOD("set_glacial_erosion", "value"), &TerrainGenerator3D::set_glacial_erosion);
	ClassDB::bind_method(D_METHOD("get_glacial_erosion"), &TerrainGenerator3D::get_glacial_erosion);
	ClassDB::bind_method(D_METHOD("set_glacial_rock_variation", "value"), &TerrainGenerator3D::set_glacial_rock_variation);
	ClassDB::bind_method(D_METHOD("get_glacial_rock_variation"), &TerrainGenerator3D::get_glacial_rock_variation);
	ClassDB::bind_method(D_METHOD("set_glacial_rock_scale", "value"), &TerrainGenerator3D::set_glacial_rock_scale);
	ClassDB::bind_method(D_METHOD("get_glacial_rock_scale"), &TerrainGenerator3D::get_glacial_rock_scale);
	ClassDB::bind_method(D_METHOD("set_glacial_inflow_balance", "value"), &TerrainGenerator3D::set_glacial_inflow_balance);
	ClassDB::bind_method(D_METHOD("get_glacial_inflow_balance"), &TerrainGenerator3D::get_glacial_inflow_balance);
	ClassDB::bind_method(D_METHOD("set_glacial_coarse_cell", "metres"), &TerrainGenerator3D::set_glacial_coarse_cell);
	ClassDB::bind_method(D_METHOD("get_glacial_coarse_cell"), &TerrainGenerator3D::get_glacial_coarse_cell);
	ClassDB::bind_method(D_METHOD("set_ice_worn_detail", "enabled"), &TerrainGenerator3D::set_ice_worn_detail);
	ClassDB::bind_method(D_METHOD("is_ice_worn_detail"), &TerrainGenerator3D::is_ice_worn_detail);
	ClassDB::bind_method(D_METHOD("set_glacial_sliding", "value"), &TerrainGenerator3D::set_glacial_sliding);
	ClassDB::bind_method(D_METHOD("get_glacial_sliding"), &TerrainGenerator3D::get_glacial_sliding);
	ClassDB::bind_method(D_METHOD("get_last_glacial_eroded"), &TerrainGenerator3D::get_last_glacial_eroded);
	ClassDB::bind_method(D_METHOD("get_last_glacial_ice_area"), &TerrainGenerator3D::get_last_glacial_ice_area);
	ClassDB::bind_method(D_METHOD("get_last_glacial_msec"), &TerrainGenerator3D::get_last_glacial_msec);
	ClassDB::bind_method(D_METHOD("set_glacial_converged", "enable"), &TerrainGenerator3D::set_glacial_converged);
	ClassDB::bind_method(D_METHOD("is_glacial_converged"), &TerrainGenerator3D::is_glacial_converged);
	ClassDB::bind_method(D_METHOD("get_last_glacial_residual"), &TerrainGenerator3D::get_last_glacial_residual);
	ClassDB::bind_method(D_METHOD("get_last_glacial_steps"), &TerrainGenerator3D::get_last_glacial_steps);
	ClassDB::bind_method(D_METHOD("get_glacier_depth", "global_position"), &TerrainGenerator3D::get_glacier_depth);
	ClassDB::bind_method(D_METHOD("set_strata_enabled", "value"), &TerrainGenerator3D::set_strata_enabled);
	ClassDB::bind_method(D_METHOD("is_strata_enabled"), &TerrainGenerator3D::is_strata_enabled);
	ClassDB::bind_method(D_METHOD("set_strata_spacing", "value"), &TerrainGenerator3D::set_strata_spacing);
	ClassDB::bind_method(D_METHOD("get_strata_spacing"), &TerrainGenerator3D::get_strata_spacing);
	ClassDB::bind_method(D_METHOD("set_strata_hard_fraction", "value"), &TerrainGenerator3D::set_strata_hard_fraction);
	ClassDB::bind_method(D_METHOD("get_strata_hard_fraction"), &TerrainGenerator3D::get_strata_hard_fraction);
	ClassDB::bind_method(D_METHOD("set_strata_hardness", "value"), &TerrainGenerator3D::set_strata_hardness);
	ClassDB::bind_method(D_METHOD("get_strata_hardness"), &TerrainGenerator3D::get_strata_hardness);
	ClassDB::bind_method(D_METHOD("set_strata_cliff_angle", "value"), &TerrainGenerator3D::set_strata_cliff_angle);
	ClassDB::bind_method(D_METHOD("get_strata_cliff_angle"), &TerrainGenerator3D::get_strata_cliff_angle);
	ClassDB::bind_method(D_METHOD("set_strata_dip", "value"), &TerrainGenerator3D::set_strata_dip);
	ClassDB::bind_method(D_METHOD("get_strata_dip"), &TerrainGenerator3D::get_strata_dip);
	ClassDB::bind_method(D_METHOD("set_strata_dip_direction", "value"), &TerrainGenerator3D::set_strata_dip_direction);
	ClassDB::bind_method(D_METHOD("get_strata_dip_direction"), &TerrainGenerator3D::get_strata_dip_direction);
	ClassDB::bind_method(D_METHOD("set_strata_wobble", "value"), &TerrainGenerator3D::set_strata_wobble);
	ClassDB::bind_method(D_METHOD("get_strata_wobble"), &TerrainGenerator3D::get_strata_wobble);
	ClassDB::bind_method(D_METHOD("set_strata_channel_area", "area"), &TerrainGenerator3D::set_strata_channel_area);
	ClassDB::bind_method(D_METHOD("get_strata_channel_area"), &TerrainGenerator3D::get_strata_channel_area);
	ClassDB::bind_method(D_METHOD("get_rock_hardness", "global_position"), &TerrainGenerator3D::get_rock_hardness);
	ClassDB::bind_method(D_METHOD("get_waterfalls", "min_area", "min_height"), &TerrainGenerator3D::get_waterfalls, DEFVAL(1.0e5), DEFVAL(5.0));
	ClassDB::bind_method(D_METHOD("get_river_sites", "min_area", "min_discharge", "run"), &TerrainGenerator3D::get_river_sites, DEFVAL(1.0e5), DEFVAL(0.0), DEFVAL(200.0));
	ClassDB::bind_method(D_METHOD("get_geology_image"), &TerrainGenerator3D::get_geology_image);
	ClassDB::bind_method(D_METHOD("get_geology_texture"), &TerrainGenerator3D::get_geology_texture);
	ClassDB::bind_static_method("TerrainGenerator3D", D_METHOD("get_geology_shader_code"), &TerrainGenerator3D::get_geology_shader_code);
	ClassDB::bind_method(D_METHOD("get_detail_shader_code"), &TerrainGenerator3D::get_detail_shader_code);
	ClassDB::bind_method(D_METHOD("get_discharge", "area"), &TerrainGenerator3D::get_discharge);
	ClassDB::bind_method(D_METHOD("set_climate_recipe", "recipe"), &TerrainGenerator3D::set_climate_recipe);
	ClassDB::bind_method(D_METHOD("get_climate_recipe"), &TerrainGenerator3D::get_climate_recipe);
	ClassDB::bind_method(D_METHOD("set_river_month", "month"), &TerrainGenerator3D::set_river_month);
	ClassDB::bind_method(D_METHOD("get_river_month"), &TerrainGenerator3D::get_river_month);
	ClassDB::bind_method(D_METHOD("has_runoff"), &TerrainGenerator3D::has_runoff);
	ClassDB::bind_method(D_METHOD("get_last_runoff_msec"), &TerrainGenerator3D::get_last_runoff_msec);
	ClassDB::bind_method(D_METHOD("get_mean_runoff"), &TerrainGenerator3D::get_mean_runoff);
	ClassDB::bind_method(D_METHOD("get_runoff_at", "global_position", "month"), &TerrainGenerator3D::get_runoff_at, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_snow_water_at", "global_position", "month"), &TerrainGenerator3D::get_snow_water_at);
	ClassDB::bind_method(D_METHOD("get_discharge_at", "global_position", "month"), &TerrainGenerator3D::get_discharge_at, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("set_ocean_edges", "edges"), &TerrainGenerator3D::set_ocean_edges);
	ClassDB::bind_method(D_METHOD("get_ocean_edges"), &TerrainGenerator3D::get_ocean_edges);
	ClassDB::bind_method(D_METHOD("set_coast_distance", "distance"), &TerrainGenerator3D::set_coast_distance);
	ClassDB::bind_method(D_METHOD("get_coast_distance"), &TerrainGenerator3D::get_coast_distance);
	ClassDB::bind_method(D_METHOD("set_coast_roughness", "distance"), &TerrainGenerator3D::set_coast_roughness);
	ClassDB::bind_method(D_METHOD("get_coast_roughness"), &TerrainGenerator3D::get_coast_roughness);
	ClassDB::bind_method(D_METHOD("set_coast_wavelength", "distance"), &TerrainGenerator3D::set_coast_wavelength);
	ClassDB::bind_method(D_METHOD("get_coast_wavelength"), &TerrainGenerator3D::get_coast_wavelength);
	ClassDB::bind_method(D_METHOD("set_sea_map", "map"), &TerrainGenerator3D::set_sea_map);
	ClassDB::bind_method(D_METHOD("get_sea_map"), &TerrainGenerator3D::get_sea_map);
	ClassDB::bind_method(D_METHOD("set_seabed_profile", "value"), &TerrainGenerator3D::set_seabed_profile);
	ClassDB::bind_method(D_METHOD("get_seabed_profile"), &TerrainGenerator3D::get_seabed_profile);
	ClassDB::bind_method(D_METHOD("set_shelf_slope", "value"), &TerrainGenerator3D::set_shelf_slope);
	ClassDB::bind_method(D_METHOD("get_shelf_slope"), &TerrainGenerator3D::get_shelf_slope);
	ClassDB::bind_method(D_METHOD("set_max_sea_depth", "depth"), &TerrainGenerator3D::set_max_sea_depth);
	ClassDB::bind_method(D_METHOD("set_plunging_cliffs", "enabled"), &TerrainGenerator3D::set_plunging_cliffs);
	ClassDB::bind_method(D_METHOD("is_plunging_cliffs"), &TerrainGenerator3D::is_plunging_cliffs);
	ClassDB::bind_method(D_METHOD("get_max_sea_depth"), &TerrainGenerator3D::get_max_sea_depth);
	ClassDB::bind_method(D_METHOD("set_beach_width", "width"), &TerrainGenerator3D::set_beach_width);
	ClassDB::bind_method(D_METHOD("get_beach_width"), &TerrainGenerator3D::get_beach_width);
	ClassDB::bind_method(D_METHOD("set_beach_slope", "slope"), &TerrainGenerator3D::set_beach_slope);
	ClassDB::bind_method(D_METHOD("get_beach_slope"), &TerrainGenerator3D::get_beach_slope);
	ClassDB::bind_method(D_METHOD("set_dunes_enabled", "enable"), &TerrainGenerator3D::set_dunes_enabled);
	ClassDB::bind_method(D_METHOD("is_dunes_enabled"), &TerrainGenerator3D::is_dunes_enabled);
	ClassDB::bind_method(D_METHOD("set_dune_belt_width", "width"), &TerrainGenerator3D::set_dune_belt_width);
	ClassDB::bind_method(D_METHOD("get_dune_belt_width"), &TerrainGenerator3D::get_dune_belt_width);
	ClassDB::bind_method(D_METHOD("set_dune_cell", "cell"), &TerrainGenerator3D::set_dune_cell);
	ClassDB::bind_method(D_METHOD("get_dune_cell"), &TerrainGenerator3D::get_dune_cell);
	ClassDB::bind_method(D_METHOD("set_dune_supply", "supply"), &TerrainGenerator3D::set_dune_supply);
	ClassDB::bind_method(D_METHOD("get_dune_supply"), &TerrainGenerator3D::get_dune_supply);
	ClassDB::bind_method(D_METHOD("set_dune_steps", "steps"), &TerrainGenerator3D::set_dune_steps);
	ClassDB::bind_method(D_METHOD("get_dune_steps"), &TerrainGenerator3D::get_dune_steps);
	ClassDB::bind_method(D_METHOD("set_dune_wind_angle", "degrees"), &TerrainGenerator3D::set_dune_wind_angle);
	ClassDB::bind_method(D_METHOD("get_dune_wind_angle"), &TerrainGenerator3D::get_dune_wind_angle);
	ClassDB::bind_method(D_METHOD("set_dune_vegetation", "amount"), &TerrainGenerator3D::set_dune_vegetation);
	ClassDB::bind_method(D_METHOD("get_dune_vegetation"), &TerrainGenerator3D::get_dune_vegetation);
	ClassDB::bind_method(D_METHOD("get_dune_height", "global_position"), &TerrainGenerator3D::get_dune_height);
	ClassDB::bind_method(D_METHOD("get_dune_stability", "global_position"), &TerrainGenerator3D::get_dune_stability);
	ClassDB::bind_method(D_METHOD("set_dune_slacks", "enable"), &TerrainGenerator3D::set_dune_slacks);
	ClassDB::bind_method(D_METHOD("is_dune_slacks"), &TerrainGenerator3D::is_dune_slacks);
	ClassDB::bind_method(D_METHOD("get_water_table_depth_at", "global_position"), &TerrainGenerator3D::get_water_table_depth_at);
	ClassDB::bind_method(D_METHOD("get_beach_at", "global_position"), &TerrainGenerator3D::get_beach_at);
	ClassDB::bind_method(D_METHOD("get_coast_exposure_at", "global_position"), &TerrainGenerator3D::get_coast_exposure_at);
	ClassDB::bind_method(D_METHOD("get_dune_rect"), &TerrainGenerator3D::get_dune_rect);
	ClassDB::bind_method(D_METHOD("get_last_dune_msec"), &TerrainGenerator3D::get_last_dune_msec);
	ClassDB::bind_method(D_METHOD("get_last_dune_volume"), &TerrainGenerator3D::get_last_dune_volume);
	ClassDB::bind_method(D_METHOD("get_last_dune_max"), &TerrainGenerator3D::get_last_dune_max);
	ClassDB::bind_method(D_METHOD("set_sand_seas_enabled", "enable"), &TerrainGenerator3D::set_sand_seas_enabled);
	ClassDB::bind_method(D_METHOD("is_sand_seas_enabled"), &TerrainGenerator3D::is_sand_seas_enabled);
	ClassDB::bind_method(D_METHOD("set_sand_sea_rect", "rect"), &TerrainGenerator3D::set_sand_sea_rect);
	ClassDB::bind_method(D_METHOD("get_sand_sea_rect"), &TerrainGenerator3D::get_sand_sea_rect);
	ClassDB::bind_method(D_METHOD("set_sand_sea_kind", "kind"), &TerrainGenerator3D::set_sand_sea_kind);
	ClassDB::bind_method(D_METHOD("get_sand_sea_kind"), &TerrainGenerator3D::get_sand_sea_kind);
	ClassDB::bind_method(D_METHOD("set_sand_sea_depth", "depth"), &TerrainGenerator3D::set_sand_sea_depth);
	ClassDB::bind_method(D_METHOD("get_sand_sea_depth"), &TerrainGenerator3D::get_sand_sea_depth);
	ClassDB::bind_method(D_METHOD("set_sand_sea_wind_angle", "degrees"), &TerrainGenerator3D::set_sand_sea_wind_angle);
	ClassDB::bind_method(D_METHOD("get_sand_sea_wind_angle"), &TerrainGenerator3D::get_sand_sea_wind_angle);
	ClassDB::bind_method(D_METHOD("set_sand_sea_scale", "scale"), &TerrainGenerator3D::set_sand_sea_scale);
	ClassDB::bind_method(D_METHOD("get_sand_sea_scale"), &TerrainGenerator3D::get_sand_sea_scale);
	ClassDB::bind_method(D_METHOD("set_sand_sea_steps", "steps"), &TerrainGenerator3D::set_sand_sea_steps);
	ClassDB::bind_method(D_METHOD("get_sand_sea_steps"), &TerrainGenerator3D::get_sand_sea_steps);
	ClassDB::bind_method(D_METHOD("set_sand_sea_edge", "edge"), &TerrainGenerator3D::set_sand_sea_edge);
	ClassDB::bind_method(D_METHOD("get_sand_sea_edge"), &TerrainGenerator3D::get_sand_sea_edge);
	ClassDB::bind_method(D_METHOD("set_sun_shadows", "enabled"), &TerrainGenerator3D::set_sun_shadows);
	ClassDB::bind_method(D_METHOD("is_sun_shadows"), &TerrainGenerator3D::is_sun_shadows);
	ClassDB::bind_method(D_METHOD("set_sun_light", "path"), &TerrainGenerator3D::set_sun_light);
	ClassDB::bind_method(D_METHOD("get_sun_light"), &TerrainGenerator3D::get_sun_light);
	ClassDB::bind_method(D_METHOD("update_sun_horizon", "to_sun"), &TerrainGenerator3D::update_sun_horizon);
	ClassDB::bind_method(D_METHOD("get_sun_horizon_image"), &TerrainGenerator3D::get_sun_horizon_image);
	ClassDB::bind_method(D_METHOD("get_last_sun_horizon_msec"), &TerrainGenerator3D::get_last_sun_horizon_msec);
	ClassDB::bind_method(D_METHOD("set_sand_sea_compound", "enabled"), &TerrainGenerator3D::set_sand_sea_compound);
	ClassDB::bind_method(D_METHOD("is_sand_sea_compound"), &TerrainGenerator3D::is_sand_sea_compound);
	ClassDB::bind_method(D_METHOD("set_sand_sea_mask", "mask"), &TerrainGenerator3D::set_sand_sea_mask);
	ClassDB::bind_method(D_METHOD("get_sand_sea_mask"), &TerrainGenerator3D::get_sand_sea_mask);
	ClassDB::bind_method(D_METHOD("set_nebkha_density", "density"), &TerrainGenerator3D::set_nebkha_density);
	ClassDB::bind_method(D_METHOD("get_nebkha_density"), &TerrainGenerator3D::get_nebkha_density);
	ClassDB::bind_method(D_METHOD("get_nebkha_height", "global_position"), &TerrainGenerator3D::get_nebkha_height);
	ClassDB::bind_method(D_METHOD("get_nebkhas", "rect"), &TerrainGenerator3D::get_nebkhas);
	ClassDB::bind_method(D_METHOD("set_solifluction_lobes", "density"), &TerrainGenerator3D::set_solifluction_lobes);
	ClassDB::bind_method(D_METHOD("get_solifluction_lobes"), &TerrainGenerator3D::get_solifluction_lobes);
	ClassDB::bind_method(D_METHOD("get_solifluction_at", "global_position"), &TerrainGenerator3D::get_solifluction_at);
	ClassDB::bind_method(D_METHOD("get_solifluction_lobe_count"), &TerrainGenerator3D::get_solifluction_lobe_count);
	ClassDB::bind_method(D_METHOD("set_oasis_count", "count"), &TerrainGenerator3D::set_oasis_count);
	ClassDB::bind_method(D_METHOD("get_oasis_count"), &TerrainGenerator3D::get_oasis_count);
	ClassDB::bind_method(D_METHOD("set_oasis_springs", "path"), &TerrainGenerator3D::set_oasis_springs);
	ClassDB::bind_method(D_METHOD("get_oasis_springs"), &TerrainGenerator3D::get_oasis_springs);
	ClassDB::bind_method(D_METHOD("get_springs"), &TerrainGenerator3D::get_springs);
	ClassDB::bind_method(D_METHOD("carve_oases"), &TerrainGenerator3D::carve_oases);
	ClassDB::bind_method(D_METHOD("get_sand_sea_height", "global_position"), &TerrainGenerator3D::get_sand_sea_height);
	ClassDB::bind_method(D_METHOD("get_sand_depth_at", "global_position"), &TerrainGenerator3D::get_sand_depth_at);
	ClassDB::bind_method(D_METHOD("get_sand_interdune_at", "global_position"), &TerrainGenerator3D::get_sand_interdune_at);
	ClassDB::bind_static_method("TerrainGenerator3D", D_METHOD("get_sand_shader_code"), &TerrainGenerator3D::get_sand_shader_code);
	ClassDB::bind_method(D_METHOD("get_last_sand_sea_msec"), &TerrainGenerator3D::get_last_sand_sea_msec);
	ClassDB::bind_method(D_METHOD("get_last_sand_sea_max"), &TerrainGenerator3D::get_last_sand_sea_max);
	ClassDB::bind_method(D_METHOD("set_lake_count", "count"), &TerrainGenerator3D::set_lake_count);
	ClassDB::bind_method(D_METHOD("get_lake_count"), &TerrainGenerator3D::get_lake_count);
	ClassDB::bind_method(D_METHOD("get_boulders", "rect", "density"), &TerrainGenerator3D::get_boulders, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("set_spray_cell", "metres"), &TerrainGenerator3D::set_spray_cell);
	ClassDB::bind_method(D_METHOD("get_spray_cell"), &TerrainGenerator3D::get_spray_cell);
	ClassDB::bind_method(D_METHOD("get_spray_potential", "global_position"), &TerrainGenerator3D::get_spray_potential);
	ClassDB::bind_method(D_METHOD("get_spray_image"), &TerrainGenerator3D::get_spray_image);
	ClassDB::bind_method(D_METHOD("set_nest_parent", "path"), &TerrainGenerator3D::set_nest_parent);
	ClassDB::bind_method(D_METHOD("get_nest_parent"), &TerrainGenerator3D::get_nest_parent);
	ClassDB::bind_method(D_METHOD("set_nest_blend", "metres"), &TerrainGenerator3D::set_nest_blend);
	ClassDB::bind_method(D_METHOD("get_nest_blend"), &TerrainGenerator3D::get_nest_blend);
	ClassDB::bind_method(D_METHOD("get_nest_count"), &TerrainGenerator3D::get_nest_count);
	ClassDB::bind_method(D_METHOD("is_nested"), &TerrainGenerator3D::is_nested);
	ClassDB::bind_method(D_METHOD("get_relief_scale"), &TerrainGenerator3D::get_relief_scale);
	ClassDB::bind_method(D_METHOD("set_spray_window", "enable"), &TerrainGenerator3D::set_spray_window);
	ClassDB::bind_method(D_METHOD("get_spray_window"), &TerrainGenerator3D::get_spray_window);
	ClassDB::bind_method(D_METHOD("get_spray_window_rect"), &TerrainGenerator3D::get_spray_window_rect);
	ClassDB::bind_method(D_METHOD("get_spray_blocks"), &TerrainGenerator3D::get_spray_blocks);
	ClassDB::bind_method(D_METHOD("update_spray_focus", "focus"), &TerrainGenerator3D::update_spray_focus);
	ClassDB::bind_method(D_METHOD("set_sky_occlusion", "enable"), &TerrainGenerator3D::set_sky_occlusion);
	ClassDB::bind_method(D_METHOD("is_sky_occlusion_enabled"), &TerrainGenerator3D::is_sky_occlusion_enabled);
	ClassDB::bind_method(D_METHOD("set_sky_cell", "metres"), &TerrainGenerator3D::set_sky_cell);
	ClassDB::bind_method(D_METHOD("get_sky_cell"), &TerrainGenerator3D::get_sky_cell);
	ClassDB::bind_method(D_METHOD("set_sky_distance", "metres"), &TerrainGenerator3D::set_sky_distance);
	ClassDB::bind_method(D_METHOD("get_sky_distance"), &TerrainGenerator3D::get_sky_distance);
	ClassDB::bind_method(D_METHOD("get_sky_visibility", "global_position"), &TerrainGenerator3D::get_sky_visibility);
	ClassDB::bind_method(D_METHOD("set_sky_far_cell", "metres"), &TerrainGenerator3D::set_sky_far_cell);
	ClassDB::bind_method(D_METHOD("get_sky_far_cell"), &TerrainGenerator3D::get_sky_far_cell);
	ClassDB::bind_method(D_METHOD("update_sky_focus", "focus", "wait"), &TerrainGenerator3D::update_sky_focus, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("is_sky_window_used"), &TerrainGenerator3D::is_sky_window_used);
	ClassDB::bind_method(D_METHOD("get_sky_window_rect"), &TerrainGenerator3D::get_sky_window_rect);
	ClassDB::bind_method(D_METHOD("get_sky_grid_cell"), &TerrainGenerator3D::get_sky_grid_cell);
	ClassDB::bind_method(D_METHOD("get_sky_image", "layer"), &TerrainGenerator3D::get_sky_image, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_last_sky_msec"), &TerrainGenerator3D::get_last_sky_msec);
	ClassDB::bind_method(D_METHOD("get_last_sky_light_msec"), &TerrainGenerator3D::get_last_sky_light_msec);
	ClassDB::bind_method(D_METHOD("update_sky_light", "panorama"), &TerrainGenerator3D::update_sky_light);
	ClassDB::bind_method(D_METHOD("set_guide_preview", "enable"), &TerrainGenerator3D::set_guide_preview);
	ClassDB::bind_method(D_METHOD("is_guide_preview"), &TerrainGenerator3D::is_guide_preview);
	ClassDB::bind_method(D_METHOD("set_guide_preview_scale", "scale"), &TerrainGenerator3D::set_guide_preview_scale);
	ClassDB::bind_method(D_METHOD("get_guide_preview_scale"), &TerrainGenerator3D::get_guide_preview_scale);
	ClassDB::bind_method(D_METHOD("guide_changed"), &TerrainGenerator3D::guide_changed);
	ClassDB::bind_method(D_METHOD("apply_touch_ups"), &TerrainGenerator3D::apply_touch_ups);
	ClassDB::bind_method(D_METHOD("touch_up_changed", "area"), &TerrainGenerator3D::touch_up_changed, DEFVAL(Rect2()));
	ClassDB::bind_method(D_METHOD("is_touching_up"), &TerrainGenerator3D::is_touching_up);
	ClassDB::bind_method(D_METHOD("get_last_touch_up_rect"), &TerrainGenerator3D::get_last_touch_up_rect);
	ClassDB::bind_method(D_METHOD("get_last_touch_up_cells"), &TerrainGenerator3D::get_last_touch_up_cells);
	ClassDB::bind_method(D_METHOD("get_last_touch_up_lakes"), &TerrainGenerator3D::get_last_touch_up_lakes);
	ClassDB::bind_method(D_METHOD("get_last_touch_up_msec"), &TerrainGenerator3D::get_last_touch_up_msec);
	ClassDB::bind_method(D_METHOD("get_last_touch_up_stages"), &TerrainGenerator3D::get_last_touch_up_stages);
	ClassDB::bind_method(D_METHOD("preview"), &TerrainGenerator3D::preview);
	ClassDB::bind_method(D_METHOD("get_last_preview_msec"), &TerrainGenerator3D::get_last_preview_msec);
	ClassDB::bind_method(D_METHOD("set_sky_light_source", "path"), &TerrainGenerator3D::set_sky_light_source);
	ClassDB::bind_method(D_METHOD("get_sky_light_source"), &TerrainGenerator3D::get_sky_light_source);
	ClassDB::bind_method(D_METHOD("set_sky_light_interval", "seconds"), &TerrainGenerator3D::set_sky_light_interval);
	ClassDB::bind_method(D_METHOD("get_sky_light_interval"), &TerrainGenerator3D::get_sky_light_interval);
	ClassDB::bind_method(D_METHOD("set_gorge_age", "years"), &TerrainGenerator3D::set_gorge_age);
	ClassDB::bind_method(D_METHOD("get_gorge_age"), &TerrainGenerator3D::get_gorge_age);
	ClassDB::bind_method(D_METHOD("set_moraine_age", "years"), &TerrainGenerator3D::set_moraine_age);
	ClassDB::bind_method(D_METHOD("get_moraine_age"), &TerrainGenerator3D::get_moraine_age);
	ClassDB::bind_method(D_METHOD("get_last_moraine_volume"), &TerrainGenerator3D::get_last_moraine_volume);
	ClassDB::bind_method(D_METHOD("set_scree_age", "years"), &TerrainGenerator3D::set_scree_age);
	ClassDB::bind_method(D_METHOD("get_scree_age"), &TerrainGenerator3D::get_scree_age);
	ClassDB::bind_method(D_METHOD("get_last_scree_volume"), &TerrainGenerator3D::get_last_scree_volume);
	ClassDB::bind_method(D_METHOD("set_meander_age", "years"), &TerrainGenerator3D::set_meander_age);
	ClassDB::bind_method(D_METHOD("get_meander_age"), &TerrainGenerator3D::get_meander_age);
	ClassDB::bind_method(D_METHOD("get_last_meander_count"), &TerrainGenerator3D::get_last_meander_count);
	ClassDB::bind_method(D_METHOD("get_last_oxbow_count"), &TerrainGenerator3D::get_last_oxbow_count);
	ClassDB::bind_method(D_METHOD("set_outwash_age", "years"), &TerrainGenerator3D::set_outwash_age);
	ClassDB::bind_method(D_METHOD("get_outwash_age"), &TerrainGenerator3D::get_outwash_age);
	ClassDB::bind_method(D_METHOD("get_last_braid_count"), &TerrainGenerator3D::get_last_braid_count);
	ClassDB::bind_method(D_METHOD("get_braidplains"), &TerrainGenerator3D::get_braidplains);
	ClassDB::bind_method(D_METHOD("set_gorge_rate", "rate"), &TerrainGenerator3D::set_gorge_rate);
	ClassDB::bind_method(D_METHOD("get_gorge_rate"), &TerrainGenerator3D::get_gorge_rate);
	ClassDB::bind_method(D_METHOD("set_fan_backfill", "enable"), &TerrainGenerator3D::set_fan_backfill);
	ClassDB::bind_method(D_METHOD("get_fan_backfill"), &TerrainGenerator3D::get_fan_backfill);
	ClassDB::bind_method(D_METHOD("get_last_slots_filled"), &TerrainGenerator3D::get_last_slots_filled);
	ClassDB::bind_method(D_METHOD("set_plunge_pools", "enable"), &TerrainGenerator3D::set_plunge_pools);
	ClassDB::bind_method(D_METHOD("get_plunge_pools"), &TerrainGenerator3D::get_plunge_pools);
	ClassDB::bind_method(D_METHOD("get_contact_springs", "min_discharge"), &TerrainGenerator3D::get_contact_springs, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("set_spring_lines", "enable"), &TerrainGenerator3D::set_spring_lines);
	ClassDB::bind_method(D_METHOD("get_spring_lines"), &TerrainGenerator3D::get_spring_lines);
	ClassDB::bind_method(D_METHOD("set_spring_infiltration", "share"), &TerrainGenerator3D::set_spring_infiltration);
	ClassDB::bind_method(D_METHOD("get_spring_infiltration"), &TerrainGenerator3D::get_spring_infiltration);
	ClassDB::bind_method(D_METHOD("set_spring_recession", "days"), &TerrainGenerator3D::set_spring_recession);
	ClassDB::bind_method(D_METHOD("get_spring_recession"), &TerrainGenerator3D::get_spring_recession);
	ClassDB::bind_method(D_METHOD("set_spring_min_discharge", "discharge"), &TerrainGenerator3D::set_spring_min_discharge);
	ClassDB::bind_method(D_METHOD("get_spring_min_discharge"), &TerrainGenerator3D::get_spring_min_discharge);
	ClassDB::bind_method(D_METHOD("set_fall_lips", "enable"), &TerrainGenerator3D::set_fall_lips);
	ClassDB::bind_method(D_METHOD("get_fall_lips"), &TerrainGenerator3D::get_fall_lips);
	ClassDB::bind_method(D_METHOD("set_inflows", "markers"), &TerrainGenerator3D::set_inflows);
	ClassDB::bind_method(D_METHOD("get_inflows"), &TerrainGenerator3D::get_inflows);
	ClassDB::bind_method(D_METHOD("set_inflow_area", "km2"), &TerrainGenerator3D::set_inflow_area);
	ClassDB::bind_method(D_METHOD("get_inflow_area"), &TerrainGenerator3D::get_inflow_area);
	ClassDB::bind_method(D_METHOD("get_inflow_cells"), &TerrainGenerator3D::get_inflow_cells);
	ClassDB::bind_method(D_METHOD("set_lakes", "markers"), &TerrainGenerator3D::set_lakes);
	ClassDB::bind_method(D_METHOD("get_lakes"), &TerrainGenerator3D::get_lakes);
	ClassDB::bind_method(D_METHOD("set_lake_depth", "depth"), &TerrainGenerator3D::set_lake_depth);
	ClassDB::bind_method(D_METHOD("get_lake_depth"), &TerrainGenerator3D::get_lake_depth);
	ClassDB::bind_method(D_METHOD("set_lake_catchment", "area"), &TerrainGenerator3D::set_lake_catchment);
	ClassDB::bind_method(D_METHOD("get_lake_catchment"), &TerrainGenerator3D::get_lake_catchment);
	ClassDB::bind_method(D_METHOD("set_lake_min_area", "area"), &TerrainGenerator3D::set_lake_min_area);
	ClassDB::bind_method(D_METHOD("get_lake_min_area"), &TerrainGenerator3D::get_lake_min_area);
	ClassDB::bind_method(D_METHOD("set_lake_spacing", "distance"), &TerrainGenerator3D::set_lake_spacing);
	ClassDB::bind_method(D_METHOD("get_lake_spacing"), &TerrainGenerator3D::get_lake_spacing);
	ClassDB::bind_method(D_METHOD("set_lake_evaporation", "rate"), &TerrainGenerator3D::set_lake_evaporation);
	ClassDB::bind_method(D_METHOD("get_lake_evaporation"), &TerrainGenerator3D::get_lake_evaporation);
	ClassDB::bind_method(D_METHOD("has_sea_result"), &TerrainGenerator3D::has_sea_result);
	ClassDB::bind_method(D_METHOD("get_last_water_msec"), &TerrainGenerator3D::get_last_water_msec);
	ClassDB::bind_method(D_METHOD("get_lake_result_count"), &TerrainGenerator3D::get_lake_result_count);
	ClassDB::bind_method(D_METHOD("get_lake_results"), &TerrainGenerator3D::get_lake_results);
	ClassDB::bind_method(D_METHOD("get_water_level", "global_position"), &TerrainGenerator3D::get_water_level);
	ClassDB::bind_method(D_METHOD("get_water_depth", "global_position"), &TerrainGenerator3D::get_water_depth);
	ClassDB::bind_method(D_METHOD("get_water_image"), &TerrainGenerator3D::get_water_image);
	ClassDB::bind_method(D_METHOD("build_water", "parent"), &TerrainGenerator3D::build_water);
	ClassDB::bind_method(D_METHOD("get_rivers", "min_area", "karst"), &TerrainGenerator3D::get_rivers, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("build_river_paths", "parent", "min_area"), &TerrainGenerator3D::build_river_paths);
	ClassDB::bind_method(D_METHOD("set_soil_production", "rate"), &TerrainGenerator3D::set_soil_production);
	ClassDB::bind_method(D_METHOD("get_soil_production"), &TerrainGenerator3D::get_soil_production);
	ClassDB::bind_method(D_METHOD("set_soil_depth_scale", "depth"), &TerrainGenerator3D::set_soil_depth_scale);
	ClassDB::bind_method(D_METHOD("get_soil_depth_scale"), &TerrainGenerator3D::get_soil_depth_scale);
	ClassDB::bind_method(D_METHOD("set_max_soil_depth", "depth"), &TerrainGenerator3D::set_max_soil_depth);
	ClassDB::bind_method(D_METHOD("get_max_soil_depth"), &TerrainGenerator3D::get_max_soil_depth);
	ClassDB::bind_method(D_METHOD("set_talus_angle", "degrees"), &TerrainGenerator3D::set_talus_angle);
	ClassDB::bind_method(D_METHOD("get_talus_angle"), &TerrainGenerator3D::get_talus_angle);
	ClassDB::bind_method(D_METHOD("set_talus_reach", "distance"), &TerrainGenerator3D::set_talus_reach);
	ClassDB::bind_method(D_METHOD("get_talus_reach"), &TerrainGenerator3D::get_talus_reach);
	ClassDB::bind_method(D_METHOD("set_river_runoff", "runoff"), &TerrainGenerator3D::set_river_runoff);
	ClassDB::bind_method(D_METHOD("get_river_runoff"), &TerrainGenerator3D::get_river_runoff);
	ClassDB::bind_method(D_METHOD("set_river_width_coefficient", "coefficient"), &TerrainGenerator3D::set_river_width_coefficient);
	ClassDB::bind_method(D_METHOD("get_river_width_coefficient"), &TerrainGenerator3D::get_river_width_coefficient);
	ClassDB::bind_method(D_METHOD("set_publish_shader_globals", "enable"), &TerrainGenerator3D::set_publish_shader_globals);
	ClassDB::bind_method(D_METHOD("is_publishing_shader_globals"), &TerrainGenerator3D::is_publishing_shader_globals);
	ClassDB::bind_method(D_METHOD("get_drainage_area", "global_position"), &TerrainGenerator3D::get_drainage_area);
	ClassDB::bind_method(D_METHOD("get_sediment_depth", "global_position"), &TerrainGenerator3D::get_sediment_depth);
	ClassDB::bind_method(D_METHOD("get_height_image"), &TerrainGenerator3D::get_height_image);
	ClassDB::bind_method(D_METHOD("get_drainage_image"), &TerrainGenerator3D::get_drainage_image);
	ClassDB::bind_method(D_METHOD("get_sediment_image"), &TerrainGenerator3D::get_sediment_image);
	ClassDB::bind_method(D_METHOD("get_uplift_image"), &TerrainGenerator3D::get_uplift_image);
	ClassDB::bind_method(D_METHOD("get_last_generate_msec"), &TerrainGenerator3D::get_last_generate_msec);
	ClassDB::bind_method(D_METHOD("get_last_write_msec"), &TerrainGenerator3D::get_last_write_msec);
	ClassDB::bind_method(D_METHOD("get_last_steps"), &TerrainGenerator3D::get_last_steps);
	ClassDB::bind_method(D_METHOD("get_last_deposition_passes"), &TerrainGenerator3D::get_last_deposition_passes);
	ClassDB::bind_method(D_METHOD("get_last_change"), &TerrainGenerator3D::get_last_change);
	ClassDB::bind_method(D_METHOD("get_last_spikes_capped"), &TerrainGenerator3D::get_last_spikes_capped);
	ClassDB::bind_method(D_METHOD("set_knob_limit", "enable"), &TerrainGenerator3D::set_knob_limit);
	ClassDB::bind_method(D_METHOD("get_knob_limit"), &TerrainGenerator3D::get_knob_limit);
	ClassDB::bind_method(D_METHOD("get_bake_button"), &TerrainGenerator3D::get_bake_button);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "guide_preview"), "set_guide_preview", "is_guide_preview");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "guide_preview_scale", PROPERTY_HINT_RANGE, "1,16,0.5"), "set_guide_preview_scale", "get_guide_preview_scale");
	ClassDB::bind_method(D_METHOD("set_generate_on_ready", "enable"), &TerrainGenerator3D::set_generate_on_ready);
	ClassDB::bind_method(D_METHOD("set_cache_stages", "enable"), &TerrainGenerator3D::set_cache_stages);
	ClassDB::bind_method(D_METHOD("is_caching_stages"), &TerrainGenerator3D::is_caching_stages);
	ClassDB::bind_method(D_METHOD("is_generate_on_ready"), &TerrainGenerator3D::is_generate_on_ready);
	ClassDB::bind_method(D_METHOD("set_water_on_ready", "enable"), &TerrainGenerator3D::set_water_on_ready);
	ClassDB::bind_method(D_METHOD("is_water_on_ready"), &TerrainGenerator3D::is_water_on_ready);
	ClassDB::bind_method(D_METHOD("set_water_river_min_area", "area"), &TerrainGenerator3D::set_water_river_min_area);
	ClassDB::bind_method(D_METHOD("get_water_river_min_area"), &TerrainGenerator3D::get_water_river_min_area);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "generate_on_ready"), "set_generate_on_ready", "is_generate_on_ready");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cache_stages"), "set_cache_stages", "is_caching_stages");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "water_on_ready"), "set_water_on_ready", "is_water_on_ready");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "water_river_min_area", PROPERTY_HINT_RANGE, "10000,100000000,10000,or_greater,suffix:m²"), "set_water_river_min_area", "get_water_river_min_area");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "generate_button", PROPERTY_HINT_TOOL_BUTTON, "Generate,Terrain", PROPERTY_USAGE_EDITOR), "", "get_bake_button");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cell_size", PROPERTY_HINT_RANGE, "0.25,256,0.25,or_greater,suffix:m"), "set_cell_size", "get_cell_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");

	ADD_GROUP("Uplift", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "uplift", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater,suffix:mm/yr"), "set_uplift", "get_uplift");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "base_uplift", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_base_uplift", "get_base_uplift");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "uplift_map", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_uplift_map", "get_uplift_map");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "ranges", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_ranges", "get_ranges");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "range_width", PROPERTY_HINT_RANGE, "1,10000,1,or_greater,suffix:m"), "set_range_width", "get_range_width");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "uplift_noise", PROPERTY_HINT_RESOURCE_TYPE, "Noise"), "set_uplift_noise", "get_uplift_noise");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "uplift_noise_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_uplift_noise_strength", "get_uplift_noise_strength");

	ADD_GROUP("Erosion", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "erodibility", PROPERTY_HINT_RANGE, "0,0.001,0.0000001,or_greater,exp"), "set_erodibility", "get_erodibility");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "area_exponent", PROPERTY_HINT_RANGE, "0.1,1,0.01"), "set_area_exponent", "get_area_exponent");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hillslope_diffusion", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m²/yr"), "set_hillslope_diffusion", "get_hillslope_diffusion");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "deposition", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_deposition", "get_deposition");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "critical_slope", PROPERTY_HINT_RANGE, "0,80,0.1,degrees"), "set_critical_slope", "get_critical_slope");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "knob_limit"), "set_knob_limit", "get_knob_limit");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flow_exponent", PROPERTY_HINT_RANGE, "0,10,0.01"), "set_flow_exponent", "get_flow_exponent");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_step", PROPERTY_HINT_RANGE, "1,1000000,1,or_greater,suffix:yr"), "set_time_step", "get_time_step");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "steps", PROPERTY_HINT_RANGE, "0,5000,1,or_greater"), "set_steps", "get_steps");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "coarse_levels", PROPERTY_HINT_RANGE, "-1,8,1"), "set_coarse_levels", "get_coarse_levels");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "refine_steps", PROPERTY_HINT_RANGE, "0,1000,1,or_greater"), "set_refine_steps", "get_refine_steps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "initial_roughness", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_initial_roughness", "get_initial_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "outlet_edges", PROPERTY_HINT_FLAGS, "-X,+X,-Z,+Z"), "set_outlet_edges", "get_outlet_edges");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sea_level", PROPERTY_HINT_NONE, "suffix:m"), "set_sea_level", "get_sea_level");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_offset", PROPERTY_HINT_NONE, "suffix:m"), "set_height_offset", "get_height_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_height", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:m"), "set_max_height", "get_max_height");
	ADD_GROUP("Imported relief", "base_height_");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "base_height_map", PROPERTY_HINT_FILE, "*.png,*.exr,*.r16,*.raw,*.r32,*.hdr"), "set_base_height_map", "get_base_height_map");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "base_height_range", PROPERTY_HINT_NONE, "suffix:m"), "set_base_height_range", "get_base_height_range");

	ADD_GROUP("Cliffs", "cliff_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cliff_ledge_spacing", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m"), "set_cliff_ledge_spacing", "get_cliff_ledge_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cliff_ledge_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cliff_ledge_strength", "get_cliff_ledge_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cliff_ledge_armour", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cliff_ledge_armour", "get_cliff_ledge_armour");
	ADD_GROUP("Detail", "detail_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "detail_enabled"), "set_detail_enabled", "is_detail_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_wavelength", PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:m"), "set_detail_wavelength", "get_detail_wavelength");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "detail_octaves", PROPERTY_HINT_RANGE, "0,12,1"), "set_detail_octaves", "get_detail_octaves");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_depth", PROPERTY_HINT_RANGE, "0,0.5,0.001"), "set_detail_depth", "get_detail_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_reach", PROPERTY_HINT_RANGE, "0.1,5,0.01"), "set_detail_reach", "get_detail_reach");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_gully_weight", PROPERTY_HINT_RANGE, "0.05,1,0.01"), "set_detail_gully_weight", "get_detail_gully_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_crest", PROPERTY_HINT_RANGE, "0,3,0.01"), "set_detail_crest", "get_detail_crest");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "detail_assumed_slope", PROPERTY_HINT_RANGE, "0.01,3,0.01"), "set_detail_assumed_slope", "get_detail_assumed_slope");

	ADD_GROUP("Tile Erosion", "tile_erosion_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "tile_erosion_enabled"), "set_tile_erosion_enabled", "is_tile_erosion_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_spacing", PROPERTY_HINT_RANGE, "0.25,16,0.25,or_greater,suffix:m"), "set_tile_erosion_spacing", "get_tile_erosion_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_tile_size", PROPERTY_HINT_RANGE, "16,4096,1,or_greater,suffix:m"), "set_tile_erosion_tile_size", "get_tile_erosion_tile_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_apron", PROPERTY_HINT_RANGE, "0,1024,1,or_greater,suffix:m"), "set_tile_erosion_apron", "get_tile_erosion_apron");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_droplets", PROPERTY_HINT_RANGE, "0,8,0.05,or_greater"), "set_tile_erosion_droplets", "get_tile_erosion_droplets");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_max_depth", PROPERTY_HINT_RANGE, "0.1,100,0.1,or_greater,suffix:m"), "set_tile_erosion_max_depth", "get_tile_erosion_max_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gully_incision", PROPERTY_HINT_RANGE, "0,4,0.05,or_greater"), "set_gully_incision", "get_gully_incision");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_erosion_rock_hardness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_tile_erosion_rock_hardness", "get_tile_erosion_rock_hardness");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tile_erosion_on_demand_side", PROPERTY_HINT_RANGE, "2,65536,1,or_greater"), "set_tile_erosion_on_demand_side", "get_tile_erosion_on_demand_side");

	ADD_GROUP("Geology", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "soil_production", PROPERTY_HINT_RANGE, "0.001,10,0.001,or_greater,suffix:mm/yr"), "set_soil_production", "get_soil_production");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "soil_depth_scale", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:m"), "set_soil_depth_scale", "get_soil_depth_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_soil_depth", PROPERTY_HINT_RANGE, "0,20,0.1,or_greater,suffix:m"), "set_max_soil_depth", "get_max_soil_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "talus_angle", PROPERTY_HINT_RANGE, "5,80,0.5,degrees"), "set_talus_angle", "get_talus_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "talus_reach", PROPERTY_HINT_RANGE, "1,1000,1,or_greater,suffix:m"), "set_talus_reach", "get_talus_reach");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "climate_recipe", PROPERTY_HINT_RESOURCE_TYPE, "ClimateRecipe"), "set_climate_recipe", "get_climate_recipe");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "river_month", PROPERTY_HINT_ENUM, "Annual mean:-1,January:0,February:1,March:2,April:3,May:4,June:5,July:6,August:7,September:8,October:9,November:10,December:11"), "set_river_month", "get_river_month");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_runoff", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:mm/yr"), "set_river_runoff", "get_river_runoff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_width_coefficient", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater"), "set_river_width_coefficient", "get_river_width_coefficient");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "publish_shader_globals"), "set_publish_shader_globals", "is_publishing_shader_globals");

	ADD_GROUP("Strata", "strata_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "strata_enabled"), "set_strata_enabled", "is_strata_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_spacing", PROPERTY_HINT_RANGE, "1,1000,0.1,or_greater,suffix:m"), "set_strata_spacing", "get_strata_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_hard_fraction", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_strata_hard_fraction", "get_strata_hard_fraction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_hardness", PROPERTY_HINT_RANGE, "1,1000,0.1,or_greater,exp"), "set_strata_hardness", "get_strata_hardness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_cliff_angle", PROPERTY_HINT_RANGE, "10,85,0.1,degrees"), "set_strata_cliff_angle", "get_strata_cliff_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_dip", PROPERTY_HINT_RANGE, "0,80,0.1,degrees"), "set_strata_dip", "get_strata_dip");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_dip_direction", PROPERTY_HINT_RANGE, "0,360,0.1,degrees"), "set_strata_dip_direction", "get_strata_dip_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_channel_area", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater,exp,suffix:m²"), "set_strata_channel_area", "get_strata_channel_area");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strata_wobble", PROPERTY_HINT_RANGE, "0,200,0.1,or_greater,suffix:m"), "set_strata_wobble", "get_strata_wobble");

	ADD_GROUP("Glacial", "glacial_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glacial_enabled"), "set_glacial_enabled", "is_glacial_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_ela", PROPERTY_HINT_RANGE, "-1000,5000,1,or_greater,or_less,suffix:m"), "set_glacial_ela", "get_glacial_ela");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glacial_ela_from_climate"), "set_glacial_ela_from_climate", "get_glacial_ela_from_climate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_ela_depression", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m"), "set_glacial_ela_depression", "get_glacial_ela_depression");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_share", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_glacial_share", "get_glacial_share");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_final", PROPERTY_HINT_RANGE, "0,1000000,100,or_greater,suffix:yr"), "set_glacial_final", "get_glacial_final");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_erosion", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,exp"), "set_glacial_erosion", "get_glacial_erosion");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_sliding", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_glacial_sliding", "get_glacial_sliding");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_rock_variation", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_glacial_rock_variation", "get_glacial_rock_variation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_rock_scale", PROPERTY_HINT_RANGE, "16,4000,1,suffix:m"), "set_glacial_rock_scale", "get_glacial_rock_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_inflow_balance", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater,suffix:m/yr"), "set_glacial_inflow_balance", "get_glacial_inflow_balance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glacial_converged"), "set_glacial_converged", "is_glacial_converged");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glacial_coarse_cell", PROPERTY_HINT_RANGE, "0,512,1,suffix:m"), "set_glacial_coarse_cell", "get_glacial_coarse_cell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ice_worn_detail"), "set_ice_worn_detail", "is_ice_worn_detail");

	ADD_GROUP("Coast", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ocean_edges", PROPERTY_HINT_FLAGS, "-X,+X,-Z,+Z"), "set_ocean_edges", "get_ocean_edges");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "coast_distance", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:m"), "set_coast_distance", "get_coast_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "coast_roughness", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:m"), "set_coast_roughness", "get_coast_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "coast_wavelength", PROPERTY_HINT_RANGE, "10,20000,1,or_greater,suffix:m"), "set_coast_wavelength", "get_coast_wavelength");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sea_map", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_sea_map", "get_sea_map");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "seabed_profile", PROPERTY_HINT_RANGE, "0,0.5,0.001,or_greater"), "set_seabed_profile", "get_seabed_profile");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shelf_slope", PROPERTY_HINT_RANGE, "0,0.1,0.0001,or_greater"), "set_shelf_slope", "get_shelf_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_sea_depth", PROPERTY_HINT_RANGE, "0.1,1000,0.1,or_greater,suffix:m"), "set_max_sea_depth", "get_max_sea_depth");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "plunging_cliffs"), "set_plunging_cliffs", "is_plunging_cliffs");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "beach_width", PROPERTY_HINT_RANGE, "0,500,0.1,or_greater,suffix:m"), "set_beach_width", "get_beach_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "beach_slope", PROPERTY_HINT_RANGE, "0.001,1,0.001"), "set_beach_slope", "get_beach_slope");
	ADD_SUBGROUP("Dunes", "dune");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dunes_enabled"), "set_dunes_enabled", "is_dunes_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dune_belt_width", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m"), "set_dune_belt_width", "get_dune_belt_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dune_cell", PROPERTY_HINT_RANGE, "0.5,16,0.1,suffix:m"), "set_dune_cell", "get_dune_cell");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dune_supply", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m³/m"), "set_dune_supply", "get_dune_supply");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "dune_steps", PROPERTY_HINT_RANGE, "0,20000,1,or_greater"), "set_dune_steps", "get_dune_steps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dune_wind_angle", PROPERTY_HINT_RANGE, "-180,180,0.1,degrees"), "set_dune_wind_angle", "get_dune_wind_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dune_vegetation", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_dune_vegetation", "get_dune_vegetation");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dune_slacks"), "set_dune_slacks", "is_dune_slacks");
	ADD_SUBGROUP("Sand Seas", "sand_sea");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sand_seas_enabled"), "set_sand_seas_enabled", "is_sand_seas_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "sand_sea_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_sand_sea_rect", "get_sand_sea_rect");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sand_sea_kind", PROPERTY_HINT_ENUM, "Transverse,Barchan,Linear,Star"), "set_sand_sea_kind", "get_sand_sea_kind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sand_sea_depth", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m"), "set_sand_sea_depth", "get_sand_sea_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sand_sea_wind_angle", PROPERTY_HINT_RANGE, "-180,180,0.1,degrees"), "set_sand_sea_wind_angle", "get_sand_sea_wind_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sand_sea_scale", PROPERTY_HINT_RANGE, "0.5,64,0.1,suffix:m"), "set_sand_sea_scale", "get_sand_sea_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sand_sea_steps", PROPERTY_HINT_RANGE, "0,5000,1,or_greater"), "set_sand_sea_steps", "get_sand_sea_steps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sand_sea_edge", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:m"), "set_sand_sea_edge", "get_sand_sea_edge");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sun_shadows"), "set_sun_shadows", "is_sun_shadows");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sun_shadow_window"), "set_sun_shadow_window", "is_sun_shadow_window");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sun_light", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D"), "set_sun_light", "get_sun_light");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sand_sea_compound"), "set_sand_sea_compound", "is_sand_sea_compound");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sand_sea_mask", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "set_sand_sea_mask", "get_sand_sea_mask");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "oasis_count", PROPERTY_HINT_RANGE, "0,64,1"), "set_oasis_count", "get_oasis_count");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "oasis_springs", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_oasis_springs", "get_oasis_springs");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "nebkha_density", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_nebkha_density", "get_nebkha_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "solifluction_lobes", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_solifluction_lobes", "get_solifluction_lobes");
	ADD_GROUP("Lakes", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "lake_count", PROPERTY_HINT_RANGE, "0,256,1"), "set_lake_count", "get_lake_count");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "lakes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_lakes", "get_lakes");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_depth", PROPERTY_HINT_RANGE, "1,200,0.1,or_greater,suffix:m"), "set_lake_depth", "get_lake_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_catchment", PROPERTY_HINT_RANGE, "0,1e9,1,or_greater,suffix:m²"), "set_lake_catchment", "get_lake_catchment");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_min_area", PROPERTY_HINT_RANGE, "0,1e8,1,or_greater,suffix:m²"), "set_lake_min_area", "get_lake_min_area");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_spacing", PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m"), "set_lake_spacing", "get_lake_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_evaporation", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:mm/yr"), "set_lake_evaporation", "get_lake_evaporation");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fall_lips"), "set_fall_lips", "get_fall_lips");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "spring_lines"), "set_spring_lines", "get_spring_lines");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spring_infiltration", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_spring_infiltration", "get_spring_infiltration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spring_recession", PROPERTY_HINT_RANGE, "1,1000,1,or_greater,suffix:days"), "set_spring_recession", "get_spring_recession");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spring_min_discharge", PROPERTY_HINT_RANGE, "0,10,0.0001,or_greater,suffix:m³/s"), "set_spring_min_discharge", "get_spring_min_discharge");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "plunge_pools"), "set_plunge_pools", "get_plunge_pools");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fan_backfill"), "set_fan_backfill", "get_fan_backfill");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gorge_age", PROPERTY_HINT_RANGE, "0,100000,100,or_greater,suffix:yr"), "set_gorge_age", "get_gorge_age");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "moraine_age", PROPERTY_HINT_RANGE, "0,20000,100,or_greater,suffix:yr"), "set_moraine_age", "get_moraine_age");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scree_age", PROPERTY_HINT_RANGE, "0,20000,100,or_greater,suffix:yr"), "set_scree_age", "get_scree_age");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "meander_age", PROPERTY_HINT_RANGE, "0,20000,100,or_greater,suffix:yr"), "set_meander_age", "get_meander_age");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "outwash_age", PROPERTY_HINT_RANGE, "0,20000,100,or_greater,suffix:yr"), "set_outwash_age", "get_outwash_age");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gorge_rate", PROPERTY_HINT_RANGE, "0,0.1,0.0001,or_greater"), "set_gorge_rate", "get_gorge_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spray_cell", PROPERTY_HINT_RANGE, "0,32,0.5,suffix:m"), "set_spray_cell", "get_spray_cell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "spray_window"), "set_spray_window", "get_spray_window");
	ADD_GROUP("Nest", "nest_");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "nest_parent", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "TerrainGenerator3D"), "set_nest_parent", "get_nest_parent");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "nest_blend", PROPERTY_HINT_RANGE, "0,4096,1,or_greater,suffix:m"), "set_nest_blend", "get_nest_blend");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sky_occlusion"), "set_sky_occlusion", "is_sky_occlusion_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sky_cell", PROPERTY_HINT_RANGE, "1,64,0.5,suffix:m"), "set_sky_cell", "get_sky_cell");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sky_far_cell", PROPERTY_HINT_RANGE, "1,256,1,suffix:m"), "set_sky_far_cell", "get_sky_far_cell");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sky_light_source", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WorldEnvironment,Camera3D"), "set_sky_light_source", "get_sky_light_source");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sky_light_interval", PROPERTY_HINT_RANGE, "0,60,0.1,suffix:s"), "set_sky_light_interval", "get_sky_light_interval");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sky_distance", PROPERTY_HINT_RANGE, "0,20000,10,suffix:m"), "set_sky_distance", "get_sky_distance");
	ADD_GROUP("Inflows", "inflow");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "inflows", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_inflows", "get_inflows");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inflow_area", PROPERTY_HINT_RANGE, "0,10000,0.1,or_greater,suffix:km²"), "set_inflow_area", "get_inflow_area");

	ADD_GROUP("Output", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "terrain"), "set_terrain", "get_terrain");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "deformer", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "TerrainDeformer3D"), "set_deformer", "get_deformer");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "ground_mesh", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MeshInstance3D"), "set_ground_mesh", "get_ground_mesh");

	ClassDB::bind_method(D_METHOD("add_hole", "box"), &TerrainGenerator3D::add_hole);
	ClassDB::bind_method(D_METHOD("clear_holes"), &TerrainGenerator3D::clear_holes);
	ClassDB::bind_method(D_METHOD("is_hole", "global_position"), &TerrainGenerator3D::is_hole);
	ClassDB::bind_method(D_METHOD("get_hole_count"), &TerrainGenerator3D::get_hole_count);
	ClassDB::bind_method(D_METHOD("get_holes"), &TerrainGenerator3D::get_holes);
	ADD_SIGNAL(MethodInfo("holes_changed", PropertyInfo(Variant::RECT2, "rect")));
	ADD_SIGNAL(MethodInfo("changing"));
	ADD_SIGNAL(MethodInfo("generated"));
	ADD_SIGNAL(MethodInfo("written", PropertyInfo(Variant::INT, "vertices")));

	BIND_ENUM_CONSTANT(SAND_SEA_TRANSVERSE);
	BIND_ENUM_CONSTANT(SAND_SEA_BARCHAN);
	BIND_ENUM_CONSTANT(SAND_SEA_LINEAR);
	BIND_ENUM_CONSTANT(SAND_SEA_STAR);
	BIND_ENUM_CONSTANT(OUTLET_NEGATIVE_X);
	BIND_ENUM_CONSTANT(OUTLET_POSITIVE_X);
	BIND_ENUM_CONSTANT(OUTLET_NEGATIVE_Z);
	BIND_ENUM_CONSTANT(OUTLET_POSITIVE_Z);
}

void TerrainGenerator3D::set_spring_lines(bool p_enable) {
	MutexLock lock(spring_mutex);
	spring_lines = p_enable;
	spring_cache_valid = false;
}

void TerrainGenerator3D::set_spring_infiltration(real_t p_value) {
	MutexLock lock(spring_mutex);
	spring_infiltration = CLAMP(p_value, real_t(0.0), real_t(1.0));
	spring_cache_valid = false;
}

void TerrainGenerator3D::set_spring_recession(real_t p_days) {
	MutexLock lock(spring_mutex);
	spring_recession = MAX(p_days, real_t(1.0));
	spring_cache_valid = false;
}

void TerrainGenerator3D::set_spring_min_discharge(real_t p_value) {
	MutexLock lock(spring_mutex);
	spring_min_discharge = MAX(p_value, real_t(0.0));
	spring_cache_valid = false;
}
