/**************************************************************************/
/*  water_current_bend.h                                                  */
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

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/os/thread.h"
#include "core/templates/local_vector.h"

#include "modules/world/world_contracts.h"
#include "servers/rendering/rendering_perf_features.h"

// A river's current laying the ground cover over (docs/ideas/world-links.md, flowing water → reeds, grass): a coarse
// square of the drag the water puts on a submerged stem, from WorldWater's surface and flow, which the trample fields
// (GrassField3D's own, VegetationField3D's ContactTrample) take wherever it bends harder than the bodies do, so the
// grass and plants that read the field (grass_trample_map) lean downstream and lie flat in a fast current.
//
// How far: the Cauchy number Ca = rho Cd b U^2 l^3 / (E I), drag against stiffness over the wetted length l (the
// depth up to the stem's own height); a flexible blade reconfigures and its effective length falls as Ca^-1/3 (Luhar
// and Nepf 2011, "Flow-induced reconfiguration of buoyant and flexible aquatic vegetation"), so the share laid down
// is 1 - (1 + Ca)^-1/3. A grass blade (b 4 mm, E I 5e-5 N m2, Cd 1.2) lies half over at 5 cm/s in 30 cm of water and
// flat past 30 cm/s, as grass in a flooded meadow does. The shaders soften it for stiff stems (reeds, rushes) by their
// own stiffness. Above the surface nothing changes: the wind keeps the rest.
class WaterCurrentBend {
	static constexpr int STRIDE = 4; // texels of the trample field per sample
	static constexpr float PERIOD = 0.25f; // s until every sample was taken again (the current changes slowly)
	static constexpr int QUIET_PASSES = 8; // A sample with no bend round it is taken every so many PERIODs (2 s).
	static constexpr float RHO = 1000.0f, CD = 1.2f, WIDTH = 0.004f, EI = 5e-5f, STEM = 0.4f;

	// The samples: a lattice on whole multiples of STRIDE texels in the world, so one stays where it is while the field
	// follows the camera. A step samples only the rows and columns the lattice comes onto (as a geometry clipmap's
	// update, Losasso and Hoppe 2004), and the rest is sampled again a few rows at a time, all of it in PERIOD: 0.25 s
	// of current was one 3 ms step, and a walking camera took it on every texel it crossed. The sweep passes over most
	// samples without a bend, their own or a neighbour's: only where the current holds blades down or is about to can the
	// answer be another a quarter of a second later (a narrow band, as level set methods keep one: Adalsteinsson and
	// Sethian 1995). Reading a river's surface is what a step costs.
	struct Lattice {
		Vector2i origin; // in samples
		int n = 0; // samples a side
		float texel = 0.0f;
		uint64_t ground_key = 0;
		uint64_t step = 0; // the engine step the sweep last moved on in
		float rows_due = 0.0f;
		int row = 0; // the sweep's next
		uint32_t pass = 0; // sweeps ended
		bool valid = false;
		bool any = false;
		LocalVector<Vector2> coarse; // bend per sample
		LocalVector<uint8_t> cell_wet; // per cell, (n - 1) a side: any corner bent
	};
	Lattice own; // what apply() reads: this field's own, or a copy of the shared one
	Vector2i offset; // the trample field's origin in the lattice, texels

	// One lattice shared by every field over the same square and ground (the valley's grass fields all trample the same
	// square round the camera): the first field of a frame moves it on, the others copy it. Main thread only.
	static constexpr int SHARED_SLOTS = 4;
	static constexpr int SHARED_MOVE = 4; // samples: further off is another field's square, or a jump
	static Lattice *_shared_slots() {
		static Lattice slots[SHARED_SLOTS];
		return slots;
	}
	static int &_shared_next() {
		static int next = 0;
		return next;
	}

	template <typename G>
	static void _step(Lattice &l, const Vector2i &p_origin, float p_rows, const G &p_ground) {
		static thread_local LocalVector<int> todo; // the samples to take
		static thread_local LocalVector<Vector3> points;
		static thread_local LocalVector<float> surfaces;
		const int n = l.n;
		WorldWater *water = WorldContracts::water();
		if (!water || !water->has_provider()) {
			l.valid = false; // all of it once there is water
			l.any = false;
			return;
		}
		const WorldWaterGlance glance; // A slow map: it keeps no unseen water awake.
		todo.clear();
		const Vector2i move = p_origin - l.origin;
		l.origin = p_origin;
		if (!l.valid || Math::abs(move.x) >= n || Math::abs(move.y) >= n) {
			l.coarse.resize(n * n);
			for (int i = 0; i < n * n; i++) {
				todo.push_back(i);
			}
			l.row = 0;
			l.rows_due = 0.0f;
		} else {
			if (move != Vector2i()) {
				const size_t bytes = size_t(n - Math::abs(move.x)) * sizeof(Vector2);
				Vector2 *w = l.coarse.ptr();
				for (int k = 0; k < n - Math::abs(move.y); k++) {
					const int z = move.y >= 0 ? k : n - 1 - k; // from the side the rows move to
					memmove(w + z * n + MAX(-move.x, 0), w + (z + move.y) * n + MAX(move.x, 0), bytes);
				}
			}
			l.row = Math::posmod(l.row - move.y, n); // the sweep goes on at the same place in the world
			l.rows_due = MIN(l.rows_due + p_rows, float(n));
			const int rows = int(l.rows_due);
			l.rows_due -= rows;
			const auto quiet = [&l, n](int p_x, int p_z) {
				for (int z = MAX(p_z - 1, 0); z <= MIN(p_z + 1, n - 1); z++) {
					for (int x = MAX(p_x - 1, 0); x <= MIN(p_x + 1, n - 1); x++) {
						if (l.coarse[z * n + x] != Vector2()) {
							return false;
						}
					}
				}
				return true;
			};
			for (int z = 0; z < n; z++) {
				const int ahead = Math::posmod(z - l.row, n);
				const bool due = ahead < rows;
				const uint32_t turn = l.pass + (l.row + ahead >= n ? 1 : 0) + uint32_t(l.origin.x + 3 * (l.origin.y + z));
				const bool fresh = z + move.y < 0 || z + move.y >= n; // Rows the lattice came onto.
				for (int x = 0; x < n; x++) {
					if (fresh || x + move.x < 0 || x + move.x >= n || (due && ((turn + uint32_t(x)) % QUIET_PASSES == 0 || !quiet(x, z)))) {
						todo.push_back(z * n + x);
					}
				}
			}
			l.pass += (l.row + rows) / n;
			l.row = (l.row + rows) % n;
		}
		if (todo.is_empty() && l.valid) {
			return;
		}
		l.valid = true;
		// The surface heights in one batch (WorldWater::heights_at gives height_at's answer, each producer's reads in
		// one run); the flow only where there is water over the ground.
		const int count = todo.size();
		points.resize(count);
		surfaces.resize(count);
		for (int i = 0; i < count; i++) {
			Vector3 p((l.origin.x + todo[i] % n) * STRIDE * l.texel, 0.0f, (l.origin.y + todo[i] / n) * STRIDE * l.texel);
			p.y = p_ground(p);
			points[i] = p;
		}
		// On this thread, not the pool's: a main-thread wait for a worker group queues behind any long job on the pool
		// (the valley's grass steps sat idle up to 100 ms for 1 ms of reads).
		water->heights_at(points.ptr(), count, surfaces.ptr(), false);
		perf_feature_add(PERF_GRASS_CURRENT_READS, count);
		for (int i = 0; i < count; i++) {
			const Vector3 &p = points[i];
			const float surface = surfaces[i];
			l.coarse[todo[i]] = Math::is_finite(surface) && surface > p.y ? bend_for(surface - p.y, water->flow_at(p)) : Vector2();
		}
		// Which cells have any bend at a corner: apply() skips the texels of the rest.
		l.any = false;
		for (const Vector2 &b : l.coarse) {
			l.any = l.any || b.length_squared() > 1e-6f;
		}
		l.cell_wet.resize((n - 1) * (n - 1));
		for (int z = 0; z < n - 1; z++) {
			for (int x = 0; x < n - 1; x++) {
				const Vector2 *c = &l.coarse[z * n + x];
				l.cell_wet[z * (n - 1) + x] = c[0].length_squared() > 0.0f || c[1].length_squared() > 0.0f || c[n].length_squared() > 0.0f || c[n + 1].length_squared() > 0.0f;
			}
		}
	}

public:
	static Vector2 bend_for(float p_depth, const Vector3 &p_flow) {
		const Vector2 u(p_flow.x, p_flow.z);
		const float speed = u.length();
		if (p_depth <= 0.01f || speed < 0.01f) {
			return Vector2();
		}
		const float l = MIN(p_depth, STEM);
		const float ca = RHO * CD * WIDTH * speed * speed * l * l * l / EI;
		const float share = 1.0f - Math::pow(1.0f + ca, -1.0f / 3.0f);
		return u / speed * share;
	}

	// Moves the samples with the trample field (its origin, texels a side and their size) and takes those due;
	// p_ground(pos) gives the ground height, and p_ground_key names that ground (fields with equal keys and grids share
	// samples; 0 shares nothing).
	template <typename G>
	void update(const Vector2i &p_origin, int p_res, float p_texel, double p_delta, const G &p_ground, uint64_t p_ground_key = 0) {
		const auto sample = [](int p_at) { return p_at >= 0 ? p_at / STRIDE : -((-p_at + STRIDE - 1) / STRIDE); };
		const Vector2i at(sample(p_origin.x), sample(p_origin.y));
		offset = p_origin - at * STRIDE;
		const int n = (p_res + STRIDE - 1) / STRIDE + 2; // one more than the field spans, for the offset
		if (p_ground_key == 0 || !Thread::is_main_thread()) {
			if (own.n != n || own.texel != p_texel || own.ground_key != 0) {
				own = Lattice();
				own.n = n;
				own.texel = p_texel;
			}
			_step(own, at, float(p_delta) / PERIOD * n, p_ground);
			return;
		}
		Lattice *slots = _shared_slots();
		Lattice *shared = nullptr;
		for (int k = 0; k < SHARED_SLOTS && !shared; k++) {
			const Vector2i move = (at - slots[k].origin).abs();
			if (slots[k].ground_key == p_ground_key && slots[k].n == n && slots[k].texel == p_texel && MAX(move.x, move.y) <= SHARED_MOVE) {
				shared = &slots[k];
			}
		}
		if (!shared) {
			shared = &slots[_shared_next()];
			_shared_next() = (_shared_next() + 1) % SHARED_SLOTS;
			*shared = Lattice();
			shared->n = n;
			shared->texel = p_texel;
			shared->ground_key = p_ground_key;
			shared->origin = at;
		}
		// Once a step, by the step's own time: two runs at a fixed frame rate then hold the same samples.
		const uint64_t step = Engine::get_singleton()->get_process_frames() + Engine::get_singleton()->get_physics_frames();
		const float rows = step != shared->step ? float(MIN(p_delta / PERIOD, 1.0) * n) : 0.0f;
		shared->step = step;
		_step(*shared, at, rows, p_ground);
		own = *shared;
	}

	// Sets each texel of p_bend (p_res a side, at the origin given to update) that the current bends harder than it
	// already is; true if any was set.
	bool apply(LocalVector<Vector2> &p_bend, int p_res) const {
		if (!own.any || (int)p_bend.size() != p_res * p_res) {
			return false;
		}
		const int res = own.n;
		const LocalVector<Vector2> &coarse = own.coarse;
		const LocalVector<uint8_t> &cell_wet = own.cell_wet;
		bool set = false;
		for (int z = 0; z < p_res; z++) {
			const float fz = float(z + offset.y) / STRIDE;
			const int z0 = MIN(int(fz), res - 2);
			const float tz = fz - z0;
			for (int x = 0; x < p_res; x++) {
				const float fx = float(x + offset.x) / STRIDE;
				const int x0 = MIN(int(fx), res - 2);
				if (!cell_wet[z0 * (res - 1) + x0]) {
					continue; // All four corners dry: the lerp is zero, which never bends harder.
				}
				const float tx = fx - x0;
				const Vector2 a = coarse[z0 * res + x0].lerp(coarse[z0 * res + x0 + 1], tx);
				const Vector2 c = coarse[(z0 + 1) * res + x0].lerp(coarse[(z0 + 1) * res + x0 + 1], tx);
				const Vector2 t = a.lerp(c, tz);
				Vector2 &b = p_bend[z * p_res + x];
				// Whatever bends less, by however little: a blade the current holds gets the same value every step,
				// so a steady current leaves the field unchanged (bend_map_changed()).
				if (t.length_squared() > b.length_squared()) {
					b = t;
					set = true;
				}
			}
		}
		return set;
	}
	bool is_any() const { return own.any; }
};
