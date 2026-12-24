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

#include "core/math/math_funcs.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/local_vector.h"

#include "modules/world/world_contracts.h"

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
	static constexpr float PERIOD = 0.25f; // s between resamples (the current changes slowly)
	static constexpr float RHO = 1000.0f, CD = 1.2f, WIDTH = 0.004f, EI = 5e-5f, STEM = 0.4f;

	LocalVector<Vector2> coarse; // bend per sample, on the trample field's texels / STRIDE
	Vector2i origin; // the trample field's origin when sampled
	int res = 0; // coarse samples a side
	float texel = 0.0f;
	double wait = 0.0;
	bool any = false;
	LocalVector<uint8_t> cell_wet; // per coarse cell, (res - 1) a side: any corner bent
	LocalVector<Vector3> points; // scratch for update()
	LocalVector<float> surfaces;

	// One sample shared by every field that samples the same grid over the same ground (the valley's grass fields
	// all trample the same square round the camera): a field due to resample takes a sample another field made less
	// than PERIOD ago, so each field's bend stays at most PERIOD old, as with its own sample. Main thread only.
	struct Shared {
		Vector2i origin;
		int res = 0;
		float texel = 0.0f;
		uint64_t ground_key = 0;
		uint64_t usec = 0;
		bool valid = false;
		bool any = false;
		LocalVector<Vector2> coarse;
		LocalVector<uint8_t> cell_wet;
	};
	static constexpr int SHARED_SLOTS = 4;
	static Shared *_shared_slots() {
		static Shared slots[SHARED_SLOTS];
		return slots;
	}
	static int &_shared_next() {
		static int next = 0;
		return next;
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

	// Resamples when due or when the trample field moved; p_ground(pos) gives the ground height, and p_ground_key
	// names that ground (fields with equal keys and grids share samples; 0 shares nothing).
	template <typename G>
	void update(const Vector2i &p_origin, int p_res, float p_texel, double p_delta, const G &p_ground, uint64_t p_ground_key = 0) {
		wait -= p_delta;
		const int n = (p_res + STRIDE - 1) / STRIDE + 1;
		if (wait > 0.0 && p_origin == origin && n == res && p_texel == texel) {
			return;
		}
		wait = PERIOD;
		origin = p_origin;
		res = n;
		texel = p_texel;
		const bool main = Thread::is_main_thread();
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		if (p_ground_key != 0 && main) {
			Shared *slots = _shared_slots();
			for (int k = 0; k < SHARED_SLOTS; k++) {
				const Shared &sh = slots[k];
				const uint64_t age = now - sh.usec;
				if (sh.valid && sh.ground_key == p_ground_key && sh.origin == origin && sh.res == n && sh.texel == texel && age < uint64_t(PERIOD * 1e6f)) {
					coarse = sh.coarse;
					cell_wet = sh.cell_wet;
					any = sh.any;
					wait = PERIOD - double(age) * 1e-6; // due when that sample turns PERIOD old
					return;
				}
			}
		}
		coarse.resize(n * n);
		any = false;
		WorldWater *water = WorldContracts::water();
		if (!water || !water->has_provider()) {
			for (Vector2 &c : coarse) {
				c = Vector2();
			}
			return;
		}
		// The surface heights in one batch (WorldWater::heights_at gives height_at's answer, each producer's reads in
		// one run); the flow only where there is water over the ground.
		points.resize(n * n);
		surfaces.resize(n * n);
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				Vector3 p((origin.x + x * STRIDE) * texel, 0.0f, (origin.y + z * STRIDE) * texel);
				p.y = p_ground(p);
				points[z * n + x] = p;
			}
		}
		// On this thread, not the pool's: a main-thread wait for a worker group queues behind any long job on the pool
		// (the valley's grass steps sat idle up to 100 ms for 1 ms of reads); the reads themselves cost about 3 ms.
		water->heights_at(points.ptr(), n * n, surfaces.ptr(), false);
		for (int i = 0; i < n * n; i++) {
			const Vector3 &p = points[i];
			const float surface = surfaces[i];
			Vector2 b;
			if (Math::is_finite(surface) && surface > p.y) {
				b = bend_for(surface - p.y, water->flow_at(p));
			}
			coarse[i] = b;
			any = any || b.length_squared() > 1e-6f;
		}
		// Which coarse cells have any bend at a corner: apply() skips the texels of the rest.
		cell_wet.resize((n - 1) * (n - 1));
		for (int z = 0; z < n - 1; z++) {
			for (int x = 0; x < n - 1; x++) {
				const int i = z * n + x;
				cell_wet[z * (n - 1) + x] = coarse[i].length_squared() > 0.0f || coarse[i + 1].length_squared() > 0.0f || coarse[i + n].length_squared() > 0.0f || coarse[i + n + 1].length_squared() > 0.0f;
			}
		}
		if (p_ground_key != 0 && main) {
			Shared &sh = _shared_slots()[_shared_next()];
			_shared_next() = (_shared_next() + 1) % SHARED_SLOTS;
			sh.valid = true;
			sh.origin = origin;
			sh.res = n;
			sh.texel = texel;
			sh.ground_key = p_ground_key;
			sh.usec = now;
			sh.any = any;
			sh.coarse = coarse;
			sh.cell_wet = cell_wet;
		}
	}

	// Sets each texel of p_bend (p_res a side, at the origin given to update) that the current bends harder than it
	// already is; true if any was set.
	bool apply(LocalVector<Vector2> &p_bend, int p_res) const {
		if (!any || (int)p_bend.size() != p_res * p_res) {
			return false;
		}
		bool set = false;
		for (int z = 0; z < p_res; z++) {
			const float fz = float(z) / STRIDE;
			const int z0 = MIN(int(fz), res - 2);
			const float tz = fz - z0;
			for (int x = 0; x < p_res; x++) {
				const float fx = float(x) / STRIDE;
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
	bool is_any() const { return any; }
};
