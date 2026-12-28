/**************************************************************************/
/*  cave_network_3d.cpp                                                   */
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


#include "cave_network_3d.h"

#include "rock_field_3d.h"

#include "core/math/geometry_2d.h"
#include "core/math/random_pcg.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"
#include "modules/terrain_deform/terrain_erosion_filter.h"
#include "modules/terrain_deform/terrain_generator_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/reflection_probe.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/curve.h"
#include "scene/main/viewport.h"
#include "scene/resources/material.h"
#include "scene/resources/multimesh.h"

TerrainGenerator3D *CaveNetwork3D::_get_generator() const {
	if (generator_path.is_empty() || !is_inside_tree()) {
		return nullptr;
	}
	return Object::cast_to<TerrainGenerator3D>(get_node_or_null(generator_path));
}

namespace {

struct CaveGraph {
	LocalVector<Vector3> p;
	LocalVector<LocalVector<int>> nbr;
	LocalVector<LocalVector<float>> cost;
};

// Least-cost paths from a set of sources (Dijkstra; the graph is small enough that A* buys little, and one search
// from a key point serves every pair it is in).
void cave_dijkstra(const CaveGraph &p_g, const LocalVector<int> &p_sources, LocalVector<float> &r_dist, LocalVector<int> &r_parent) {
	const int n = int(p_g.p.size());
	r_dist.resize(n);
	r_parent.resize(n);
	for (int i = 0; i < n; i++) {
		r_dist[i] = 1e30f;
		r_parent[i] = -1;
	}
	struct Item {
		float d;
		int i;
	};
	struct ItemLess {
		_FORCE_INLINE_ bool operator()(const Item &p_a, const Item &p_b) const { return p_a.d > p_b.d; } // a min-heap
	};
	LocalVector<Item> heap;
	for (int s : p_sources) {
		r_dist[s] = 0.0f;
		heap.push_back({ 0.0f, s });
	}
	SortArray<Item, ItemLess> sorter;
	sorter.make_heap(0, heap.size(), heap.ptr());
	while (!heap.is_empty()) {
		sorter.pop_heap(0, heap.size(), heap.ptr());
		const Item it = heap[heap.size() - 1];
		heap.resize(heap.size() - 1);
		if (it.d > r_dist[it.i]) {
			continue;
		}
		const LocalVector<int> &nb = p_g.nbr[it.i];
		const LocalVector<float> &cs = p_g.cost[it.i];
		for (uint32_t k = 0; k < nb.size(); k++) {
			const float d = it.d + cs[k];
			if (d < r_dist[nb[k]]) {
				r_dist[nb[k]] = d;
				r_parent[nb[k]] = it.i;
				heap.push_back({ d, nb[k] });
				sorter.push_heap(0, heap.size() - 1, 0, heap[heap.size() - 1], heap.ptr());
			}
		}
	}
}

} // namespace

bool CaveNetwork3D::_grow(Cave &r_cave, uint32_t p_seed) const {
	const TerrainGenerator3D *gen = _get_generator();
	if (!gen) {
		return false;
	}
	RandomPCG rng(p_seed);
	const Vector3 E = r_cave.entrance;
	Vector3 o = Vector3(r_cave.out.x, 0, r_cave.out.z);
	if (o.length_squared() < 1e-6f) {
		o = Vector3(0, 0, 1);
	}
	o.normalize();
	const Vector3 f = -o; // into the hill
	const Vector3 sd(-f.z, 0, f.x);
	const real_t L = cave_length;
	auto H = [&](real_t p_x, real_t p_z) -> real_t { return gen->get_height(Vector3(p_x, 0, p_z)); };
	auto dist_xz = [&](const Vector3 &p_p) -> real_t { return Vector2(p_p.x - E.x, p_p.z - E.z).length(); };
	// Rock over a passage: the least cover near the entrance, more further in (the plateau stands higher there).
	auto cover_at = [&](const Vector3 &p_p) -> real_t { return cover + MIN(real_t(0.08) * dist_xz(p_p), real_t(15.0)); };
	auto in_rock = [&](const Vector3 &p_p) -> bool { return p_p.y < H(p_p.x, p_p.z) - cover_at(p_p) && p_p.y > E.y - 60.0; };

	// Inception horizons: the bedding planes, dipping as the generator's strata do (else a gentle random dip), one
	// through the entrance's floor, every bedding_spacing above and below it, each wandering a little.
	real_t dip = Math::deg_to_rad(real_t(1.0) + real_t(3.0) * rng.randf()), dip_dir = rng.randf() * Math::TAU;
	if (gen->is_strata_enabled()) {
		dip = Math::deg_to_rad(gen->get_strata_dip());
		dip_dir = Math::deg_to_rad(gen->get_strata_dip_direction());
	}
	const Vector3 dd(Math::sin(dip_dir), 0, -Math::cos(dip_dir)); // clockwise from north (-z)
	const real_t tan_dip = Math::tan(dip);
	const uint32_t hseed = p_seed * 2654435761u + 7u;
	auto bed_q = [&](const Vector3 &p_p) -> real_t {
		return p_p.y - E.y + tan_dip * dd.dot(p_p - E) + 1.5 * (TerrainErosionFilter::fbm(hseed, p_p.x, p_p.z, 120.0, 2) - 0.5);
	};
	auto bed_dist = [&](const Vector3 &p_p) -> real_t {
		const real_t q = bed_q(p_p);
		return Math::abs(q - Math::round(q / bedding_spacing) * bedding_spacing);
	};
	// The water table: the spring at the entrance, rising gently into the hill.
	auto water = [&](const Vector3 &p_p) -> real_t { return E.y + 1.0 + 0.012 * dist_xz(p_p); };
	// Two joint sets, near orthogonal, vertical.
	const real_t ja = rng.randf() * Math::PI;
	const Vector3 n1(Math::cos(ja), 0, Math::sin(ja));
	const real_t jb = ja + Math::PI * 0.5 + (rng.randf() - 0.5f) * 0.35f;
	const Vector3 n2(Math::cos(jb), 0, Math::sin(jb));

	CaveGraph g;
	// Key points: the start of the passage a few metres in, and sinks under closed hollows on the ground above
	// (dolines drain into the cave), deep enough to be in rock.
	const Vector3 k0 = E + f * 6.0 + Vector3(0, 1.2, 0);
	LocalVector<int> keys;
	g.p.push_back(k0);
	keys.push_back(0);
	struct Sink {
		Vector3 p;
		real_t score;
	};
	LocalVector<Sink> sinks;
	for (int i = 0; i < 120; i++) {
		const float draw_1 = rng.randf();
		const float draw_2 = rng.randf();
		const Vector3 c = E + f * (30.0 + (L - 30.0) * draw_2) + sd * ((draw_1 - 0.5f) * L);
		const real_t hc = H(c.x, c.z);
		if (hc < E.y + 15.0) {
			continue;
		}
		real_t ring = 0.0;
		for (int k = 0; k < 6; k++) {
			const real_t a = real_t(k) * Math::TAU / 6.0;
			ring += H(c.x + Math::cos(a) * 20.0, c.z + Math::sin(a) * 20.0);
		}
		const real_t hollow = ring / 6.0 - hc; // positive in a closed hollow
		sinks.push_back({ Vector3(c.x, hc - cover_at(c) - real_t(3.0), c.z), real_t(hollow + 2.0 * real_t(rng.randf())) });
	}
	struct SinkMore {
		_FORCE_INLINE_ bool operator()(const Sink &p_a, const Sink &p_b) const { return p_a.score > p_b.score; }
	};
	sinks.sort_custom<SinkMore>();
	const int want = 2 + int(rng.randf() * 2.99f);
	for (const Sink &s : sinks) {
		if (int(keys.size()) > want) {
			break;
		}
		bool far = in_rock(s.p);
		for (int k : keys) {
			far = far && g.p[k].distance_to(s.p) > 0.25 * L;
		}
		if (far) {
			keys.push_back(int(g.p.size()));
			g.p.push_back(s.p);
		}
	}
	if (keys.size() < 2) {
		return false;
	}

	// Samples in the rock: a jittered grid, denser on the bedding planes and the water table (where conduits form).
	real_t ylo = E.y - 30.0, yhi = E.y;
	for (int k : keys) {
		yhi = MAX(yhi, g.p[k].y + 15.0);
	}
	const real_t s = sample_spacing;
	auto jit = [&]() -> real_t { return (real_t(rng.randf()) - 0.5) * 0.8; };
	for (real_t u = -2.0; u <= L; u += s) {
		for (real_t v = -0.6 * L; v <= 0.6 * L; v += s) {
			const Vector3 c = E + f * u + sd * v;
			const real_t top = MIN(yhi, H(c.x, c.z));
			for (real_t y = ylo; y <= top; y += s) {
				const real_t draw_3 = jit();
				const real_t draw_4 = jit();
				const real_t draw_5 = jit();
				const Vector3 p = c + f * (draw_5 * s) + sd * (draw_4 * s) + Vector3(0, y + draw_3 * s, 0);
				if (in_rock(p)) {
					g.p.push_back(p);
				}
			}
			// The horizons and the water table through this column: a point on each, anywhere in the column (on a
			// horizon bed_q is a whole number of spacings).
			const real_t draw_6 = jit();
			const real_t draw_7 = jit();
			const Vector3 q = Vector3(c.x, E.y, c.z) + f * (draw_7 * s) + sd * (draw_6 * s);
			const real_t off = bed_q(q);
			for (real_t level = Math::floor((ylo - E.y) / bedding_spacing) * bedding_spacing; level <= yhi - E.y; level += bedding_spacing) {
				const Vector3 p(q.x, E.y + level - off, q.z);
				if (p.y >= ylo && p.y <= yhi && in_rock(p)) {
					g.p.push_back(p);
				}
			}
			const Vector3 w(q.x, water(q), q.z);
			if (in_rock(w)) {
				g.p.push_back(w);
			}
		}
	}
	const int n = int(g.p.size());
	r_cave.keys.clear();
	for (int k : keys) {
		r_cave.keys.push_back(g.p[k]);
	}

	// The nearest-neighbour graph (Paris et al. use 40; 20 keeps paths as straight here at our spacing), each edge's
	// cost the line integral of the medium's cost: cheap along a bedding plane (smoothstep of the distance to it
	// over a quarter of the spacing) and along a joint plane, a little dearer straight up, and out of the rock never.
	const real_t cell = s * 1.6;
	HashMap<Vector3i, LocalVector<int>> grid;
	auto cell_of = [&](const Vector3 &p_p) { return Vector3i(int(Math::floor(p_p.x / cell)), int(Math::floor(p_p.y / cell)), int(Math::floor(p_p.z / cell))); };
	for (int i = 0; i < n; i++) {
		grid[cell_of(g.p[i])].push_back(i);
	}
	const int knn = 20;
	g.nbr.resize(n);
	g.cost.resize(n);
	const real_t rL = MAX(real_t(0.25) * bedding_spacing, real_t(1.0));
	auto medium = [&](const Vector3 &p_p) -> real_t {
		const real_t x = MIN(bed_dist(p_p) / rL, real_t(1.0));
		return x * x * (3.0 - 2.0 * x);
	};
	struct Near {
		float d;
		int i;
		bool operator<(const Near &p_o) const { return d < p_o.d; }
	};
	LocalVector<Near> cand;
	for (int i = 0; i < n; i++) {
		cand.clear();
		const Vector3i c = cell_of(g.p[i]);
		for (int z = -1; z <= 1; z++) {
			for (int y = -1; y <= 1; y++) {
				for (int x = -1; x <= 1; x++) {
					if (const LocalVector<int> *b = grid.getptr(c + Vector3i(x, y, z))) {
						for (int j : *b) {
							if (j != i) {
								cand.push_back({ float(g.p[i].distance_to(g.p[j])), j });
							}
						}
					}
				}
			}
		}
		cand.sort();
		for (uint32_t k = 0; k < cand.size() && int(k) < knn; k++) {
			const int j = cand[k].i;
			if (j < i && g.nbr[j].find(i) >= 0) {
				continue; // already linked from the other end
			}
			const Vector3 a = g.p[i], b = g.p[j];
			const Vector3 mid = (a + b) * 0.5;
			if (!in_rock(mid) && i != 0 && j != 0) {
				continue;
			}
			const Vector3 d = (b - a) / MAX(real_t(cand[k].d), real_t(1e-4));
			const real_t joint = MIN(n1.dot(d) * n1.dot(d), n2.dot(d) * n2.dot(d)); // 0 along a joint plane
			const real_t bed = (medium(a) + 4.0 * medium(mid) + medium(b)) / 6.0;
			// Water moves along the water table (the epiphreatic trunk) and drops down shafts from the sinks to it, so
			// level and vertical travel are cheap and inclined travel dear (sin 2 theta: most at 45 degrees).
			const real_t wt = MIN(Math::abs(mid.y - water(mid)) / 8.0, real_t(1.0));
			const real_t level = Math::sqrt(MAX(real_t(1.0) - d.y * d.y, real_t(0.0)));
			const real_t incline = 2.0 * Math::abs(d.y) * level;
			const float c_ab = float(cand[k].d * (0.2 + 1.0 * bed + 0.6 * joint + 0.6 * wt * wt * (3.0 - 2.0 * wt) * level + 0.9 * incline));
			g.nbr[i].push_back(j);
			g.cost[i].push_back(c_ab);
			g.nbr[j].push_back(i);
			g.cost[j].push_back(c_ab);
		}
	}

	// Least-cost paths from every key point, then the gamma-skeleton: a pair is linked unless some third key point k
	// lies inside its gamma lune, d(a,k)^gamma + d(k,b)^gamma < d(a,b)^gamma.
	const int K = int(keys.size());
	LocalVector<LocalVector<float>> kd;
	LocalVector<LocalVector<int>> kp;
	kd.resize(K);
	kp.resize(K);
	for (int a = 0; a < K; a++) {
		LocalVector<int> src;
		src.push_back(keys[a]);
		cave_dijkstra(g, src, kd[a], kp[a]);
	}
	HashSet<uint64_t> used_edges;
	HashMap<int, int> degree;
	auto add_path = [&](const LocalVector<int> &p_parent, int p_from) {
		int i = p_from;
		while (i >= 0 && p_parent[i] >= 0) {
			const int j = p_parent[i];
			const uint64_t key = i < j ? (uint64_t(i) << 32 | uint64_t(j)) : (uint64_t(j) << 32 | uint64_t(i));
			if (!used_edges.has(key)) {
				used_edges.insert(key);
				degree[i] = (degree.has(i) ? degree[i] : 0) + 1;
				degree[j] = (degree.has(j) ? degree[j] : 0) + 1;
			}
			i = j;
		}
	};
	for (int a = 0; a < K; a++) {
		for (int b = a + 1; b < K; b++) {
			const real_t dab = kd[a][keys[b]];
			if (dab > 1e29f) {
				continue;
			}
			bool keep = true;
			for (int k = 0; k < K && keep; k++) {
				if (k == a || k == b) {
					continue;
				}
				keep = Math::pow(real_t(kd[a][keys[k]]), gamma) + Math::pow(real_t(kd[b][keys[k]]), gamma) >= Math::pow(dab, gamma);
			}
			if (keep) {
				add_path(kp[a], keys[b]);
			}
		}
	}
	if (used_edges.is_empty()) {
		return false;
	}
	// Side passages (the paper's amplification): random points in the rock joined to the network by their least-cost
	// path to it, dead ends that branch off.
	for (int m = 0; m < side_passages; m++) {
		const int t = 1 + int(rng.rand() % uint32_t(MAX(n - 1, 1)));
		if (degree.has(t)) {
			continue;
		}
		LocalVector<int> src;
		for (const KeyValue<int, int> &kv : degree) {
			src.push_back(kv.key);
		}
		LocalVector<float> dist;
		LocalVector<int> parent;
		cave_dijkstra(g, src, dist, parent);
		if (dist[t] < 1e29f && dist[t] < 0.6f * float(L)) {
			add_path(parent, t);
		}
	}

	// Chains between junctions and ends, walked into polylines.
	HashMap<int, LocalVector<int>> adj;
	for (const uint64_t e : used_edges) {
		const int a = int(e >> 32), b = int(e & 0xffffffffu);
		adj[a].push_back(b);
		adj[b].push_back(a);
	}
	HashSet<uint64_t> walked;
	LocalVector<LocalVector<Vector3>> chains;
	LocalVector<int> chain_start;
	for (const KeyValue<int, LocalVector<int>> &kv : adj) {
		if (kv.value.size() == 2 && kv.key != keys[0]) {
			continue;
		}
		for (int nb : kv.value) {
			int prev = kv.key, cur = nb;
			const uint64_t k0e = prev < cur ? (uint64_t(prev) << 32 | uint64_t(cur)) : (uint64_t(cur) << 32 | uint64_t(prev));
			if (walked.has(k0e)) {
				continue;
			}
			LocalVector<Vector3> ch;
			ch.push_back(g.p[prev]);
			while (true) {
				const uint64_t ke = prev < cur ? (uint64_t(prev) << 32 | uint64_t(cur)) : (uint64_t(cur) << 32 | uint64_t(prev));
				walked.insert(ke);
				ch.push_back(g.p[cur]);
				const LocalVector<int> &na = adj[cur];
				if (na.size() != 2 || cur == keys[0]) {
					break;
				}
				const int next = na[0] == prev ? na[1] : na[0];
				prev = cur;
				cur = next;
			}
			chains.resize(chains.size() + 1);
			chains[chains.size() - 1] = ch;
			chain_start.push_back(kv.key);
		}
	}

	// Tortuosity: each chain resampled every 3 m and its points wandered sideways (midpoint displacement of up to
	// 4 m at full tortuosity, Paris et al.), smoothly along it.
	const real_t wander = 0.05 + 3.95 * tortuosity;
	const uint32_t wseed = p_seed * 747796405u + 11u;
	r_cave.segments.clear();
	r_cave.chambers.clear();
	// The entrance passage: from the mouth's floor out at the foot in to the first key point.
	{
		Segment es;
		es.a = E + Vector3(0, 1.2, 0) - f * 1.0;
		es.b = k0;
		es.ra = 2.2f + 0.8f * rng.randf();
		es.rb = es.ra * 0.9f;
		es.type = PASSAGE_ENTRANCE;
		r_cave.segments.push_back(es);
	}
	for (uint32_t ci = 0; ci < chains.size(); ci++) {
		const LocalVector<Vector3> &ch = chains[ci];
		LocalVector<Vector3> pts;
		for (uint32_t k = 0; k + 1 < ch.size(); k++) {
			const real_t len = ch[k].distance_to(ch[k + 1]);
			const int steps = MAX(1, int(Math::ceil(len / 3.0)));
			for (int st = 0; st < steps; st++) {
				pts.push_back(ch[k].lerp(ch[k + 1], real_t(st) / real_t(steps)));
			}
		}
		pts.push_back(ch[ch.size() - 1]);
		for (uint32_t k = 1; k + 1 < pts.size(); k++) {
			const Vector3 t = (pts[k + 1] - pts[k - 1]).normalized();
			Vector3 side = t.cross(Vector3(0, 1, 0));
			if (side.length_squared() < 1e-4f) {
				side = Vector3(1, 0, 0);
			}
			side.normalize();
			const real_t ends = MIN(real_t(k), real_t(pts.size() - 1 - k)) / 3.0; // ends stay on their nodes
			const real_t w = wander * MIN(ends, real_t(1.0));
			pts[k] += side * (w * real_t(TerrainErosionFilter::fbm(wseed + ci, pts[k].x, pts[k].z, 25.0, 3) - 0.5) * 2.0);
			pts[k].y += 0.3 * w * real_t(TerrainErosionFilter::fbm(wseed + ci + 99u, pts[k].z, pts[k].x, 18.0, 2) - 0.5);
		}
		// One width per branch with a little variation along it (no size order in real caves, Paris et al.).
		const real_t r0 = (chain_start[ci] == keys[0]) ? 1.8 + 0.8 * rng.randf() : 0.7 + 1.6 * rng.randf();
		for (uint32_t k = 0; k + 1 < pts.size(); k++) {
			Segment sg;
			sg.a = pts[k];
			sg.b = pts[k + 1];
			sg.ra = float(r0 * (0.85 + 0.3 * TerrainErosionFilter::fbm(wseed + 5u, sg.a.x, sg.a.z, 15.0, 2)));
			sg.rb = float(r0 * (0.85 + 0.3 * TerrainErosionFilter::fbm(wseed + 5u, sg.b.x, sg.b.z, 15.0, 2)));
			const Vector3 m = (sg.a + sg.b) * 0.5, d = (sg.b - sg.a).normalized();
			const real_t above = m.y - water(m);
			if (Math::abs(d.y) > 0.7f) {
				sg.type = PASSAGE_SHAFT;
			} else if (above < 0.5) {
				sg.type = bed_dist(m) < 1.5 ? PASSAGE_BED : PASSAGE_TUBE;
			} else if (above < 6.0) {
				sg.type = PASSAGE_KEYHOLE;
			} else {
				sg.type = PASSAGE_CANYON;
			}
			r_cave.segments.push_back(sg);
		}
	}
	// Breakdown chambers at some junctions, kept under their cover.
	for (const KeyValue<int, LocalVector<int>> &kv : adj) {
		if (kv.value.size() < 3 || rng.randf() > chamber_chance) {
			continue;
		}
		Chamber c;
		c.center = g.p[kv.key];
		const real_t room = H(c.center.x, c.center.z) - cover_at(c.center) - c.center.y;
		const real_t rx = 4.0 + 8.0 * rng.randf();
		const float draw_8 = rng.randf();
		const float draw_9 = rng.randf();
		c.radii = Vector3(rx, CLAMP(rx * (0.35 + 0.25 * draw_9), real_t(2.0), MAX(room, real_t(2.0))), rx * (0.6 + 0.4 * draw_8));
		c.yaw = rng.randf() * Math::TAU;
		r_cave.chambers.push_back(c);
	}
	r_cave.bounds = AABB(E, Vector3());
	for (const Segment &sg : r_cave.segments) {
		r_cave.bounds.expand_to(sg.a);
		r_cave.bounds.expand_to(sg.b);
	}
	for (const Chamber &c : r_cave.chambers) {
		r_cave.bounds.expand_to(c.center + c.radii);
		r_cave.bounds.expand_to(c.center - c.radii);
	}
	const_cast<CaveNetwork3D *>(this)->last_samples = n;
	return !r_cave.segments.is_empty();
}

int CaveNetwork3D::add_cave(const Vector3 &p_entrance, const Vector3 &p_out) {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Cave c;
	c.entrance = p_entrance;
	c.out = p_out;
	const uint32_t s = uint32_t(seed) * 2246822519u ^ uint32_t(int(Math::floor(p_entrance.x)) * 73856093) ^ uint32_t(int(Math::floor(p_entrance.z)) * 19349663);
	const bool ok = _grow(c, s);
	last_build_usec = OS::get_singleton()->get_ticks_usec() - t0;
	ERR_FAIL_COND_V_MSG(!ok, -1, "CaveNetwork3D: no network could be grown here (no generator, or too little rock behind the entrance).");
	_scatter_blocks(c, s);
	_mark_streams(c, s);
	streams_dirty = true;
	_stream_finish(true); // the batch in flight reads the caves
	streamed = false;
	_fit_patch(c);
	caves.push_back(c);
	return int(caves.size()) - 1;
}

void CaveNetwork3D::clear_caves() {
	_stream_finish(false);
	streamed = false;
	caves.clear();
	streams_dirty = true;
	surges.clear();
	surges_dirty = true;
}

Array CaveNetwork3D::get_segments(int p_cave) const {
	Array out;
	const Cave *c = get_cave(p_cave);
	ERR_FAIL_NULL_V(c, out);
	for (const Segment &s : c->segments) {
		Dictionary d;
		d["a"] = s.a;
		d["b"] = s.b;
		d["radius_a"] = s.ra;
		d["radius_b"] = s.rb;
		d["type"] = int(s.type);
		d["stream"] = s.stream;
		out.push_back(d);
	}
	return out;
}

Array CaveNetwork3D::get_chambers(int p_cave) const {
	Array out;
	const Cave *c = get_cave(p_cave);
	ERR_FAIL_NULL_V(c, out);
	for (const Chamber &ch : c->chambers) {
		Dictionary d;
		d["center"] = ch.center;
		d["radii"] = ch.radii;
		d["yaw"] = ch.yaw;
		out.push_back(d);
	}
	return out;
}

Array CaveNetwork3D::get_key_points(int p_cave) const {
	Array out;
	const Cave *c = get_cave(p_cave);
	ERR_FAIL_NULL_V(c, out);
	for (const Vector3 &k : c->keys) {
		out.push_back(k);
	}
	return out;
}

// Entrances: cliff feet, as RockField3D finds its cave mouths (a wall of 50 to 76 degrees rising at least 8 m within
// 12 m of a level foot, no water there), limestone only when a RockField3D says what the rock is; at least 150 m apart.
Array CaveNetwork3D::find_entrances(const Rect2 &p_rect, int p_max) const {
	Array out;
	const TerrainGenerator3D *gen = _get_generator();
	ERR_FAIL_NULL_V(gen, out);
	const RockField3D *rocks = rock_field_path.is_empty() ? nullptr : Object::cast_to<RockField3D>(get_node_or_null(rock_field_path));
	struct Found {
		Vector3 p, out;
		real_t score;
	};
	LocalVector<Found> found;
	RandomPCG rng(uint32_t(seed) * 3266489917u + 1u);
	auto H = [&](real_t p_x, real_t p_z) -> real_t { return gen->get_height(Vector3(p_x, 0, p_z)); };
	for (real_t z = p_rect.position.y; z < p_rect.get_end().y; z += 8.0) {
		for (real_t x = p_rect.position.x; x < p_rect.get_end().x; x += 8.0) {
			const real_t e = 4.0;
			Vector3 n(H(x - e, z) - H(x + e, z), 2.0 * e, H(x, z - e) - H(x, z + e));
			if (!n.is_finite()) {
				continue; // Outside the generated heights.
			}
			n.normalize();
			if (n.y >= 0.64f || n.y <= 0.23f) {
				continue;
			}
			const Vector2 down = Vector2(n.x, n.z).normalized();
			const Vector3 foot(x + down.x * 10.0, 0, z + down.y * 10.0);
			const real_t hf = H(foot.x, foot.z);
			if (H(foot.x - down.x * 12.0, foot.z - down.y * 12.0) <= hf + 8.0 || gen->get_water_depth(Vector3(foot.x, hf, foot.z)) > 0.0) {
				continue;
			}
			bool level = true;
			for (int k = 1; k <= 4 && level; k++) {
				level = Math::abs(H(foot.x + down.x * 2.0 * k, foot.z + down.y * 2.0 * k) - hf) < 1.5;
			}
			if (!level) {
				continue;
			}
			if (rocks && rocks->get_rock_type_at(Vector3(foot.x, hf, foot.z)) != RockGenerator::ROCK_LIMESTONE) {
				continue;
			}
			// The mouth where the wall rises 1 m above the foot.
			Vector3 m(foot.x, hf, foot.z);
			for (real_t t = 0.0; t <= 14.0; t += 0.5) {
				const Vector3 q(foot.x - down.x * t, 0, foot.z - down.y * t);
				if (H(q.x, q.z) > hf + 1.0) {
					m = Vector3(q.x + down.x * 1.0, hf, q.z + down.y * 1.0);
					break;
				}
			}
			found.push_back({ m, Vector3(down.x, 0, down.y), real_t(1.0 - n.y) + real_t(0.3 * rng.randf()) });
		}
	}
	struct More {
		_FORCE_INLINE_ bool operator()(const Found &p_a, const Found &p_b) const { return p_a.score > p_b.score; }
	};
	found.sort_custom<More>();
	LocalVector<Vector3> taken;
	for (const Found &fd : found) {
		if (out.size() >= p_max) {
			break;
		}
		bool far = true;
		for (const Vector3 &t : taken) {
			far = far && Vector2(t.x - fd.p.x, t.z - fd.p.z).length() > 150.0f;
		}
		if (!far) {
			continue;
		}
		taken.push_back(fd.p);
		Dictionary d;
		d["position"] = fd.p;
		d["out"] = fd.out;
		out.push_back(d);
	}
	return out;
}


// Fallen blocks on the floors: breakdown in chambers (slabs off the roof along its beds, Ford and Williams, "Karst
// Hydrogeology and Geomorphology", ch. 7) and rounded boulders in sea caves (tumbled by the waves). Each is a box,
// slab-shaped in chambers, tilted, half sunk into the floor.
void CaveNetwork3D::_scatter_blocks(Cave &r_cave, uint32_t p_seed) const {
	RandomPCG rng(p_seed * 2654435761u + 41u);
	auto add = [&](const Vector3 &p_at, const Vector3 &p_half, real_t p_round) {
		Basis b = Basis(Vector3(0, 1, 0), rng.randf() * Math::TAU);
		const float draw_1 = rng.randf();
		const float draw_2 = rng.randf();
		const float draw_3 = rng.randf();
		b = Basis(Vector3(draw_3 - 0.5, 0, draw_2 - 0.5).normalized(), (draw_1 - 0.5) * 0.7) * b;
		Block bk;
		bk.xform = Transform3D(b.scaled_local(p_half), p_at);
		bk.inv = bk.xform.affine_inverse();
		bk.round = MIN(p_round, real_t(0.8) * MIN(p_half.x, MIN(p_half.y, p_half.z)));
		r_cave.blocks.push_back(bk);
	};
	for (const Chamber &ch : r_cave.chambers) {
		const real_t floor_y = ch.center.y - 0.55 * ch.radii.y;
		const int n = 4 + int(rng.randf() * 7.0);
		for (int i = 0; i < n; i++) {
			const real_t a = rng.randf() * Math::TAU, rr = Math::sqrt(rng.randf()) * 0.7;
			const Vector3 at = ch.center + Basis(Vector3(0, 1, 0), ch.yaw).xform(Vector3(Math::cos(a) * ch.radii.x * rr, 0, Math::sin(a) * ch.radii.z * rr));
			const real_t sz = 0.4 + 1.3 * Math::pow(double(rng.randf()), 1.8);
			const float draw_4 = rng.randf();
			const float draw_5 = rng.randf();
			add(Vector3(at.x, floor_y + sz * 0.15, at.z), Vector3(sz, sz * (0.4 + 0.3 * draw_5), sz * (0.6 + 0.4 * draw_4)), 0.12 + 0.18 * sz);
		}
	}
	if (r_cave.sea) {
		for (const Segment &sg : r_cave.segments) {
			if (sg.type != PASSAGE_SEA || rng.randf() > 0.7f) {
				continue;
			}
			const int n = 1 + int(rng.randf() * 3.0);
			for (int i = 0; i < n; i++) {
				const Vector3 m = sg.a.lerp(sg.b, rng.randf());
				const Vector3 t = (sg.b - sg.a).normalized(), side = t.cross(Vector3(0, 1, 0)).normalized();
				const real_t floor_y = m.y - 1.25 * sg.ra;
				const real_t sz = 0.25 + 0.7 * Math::pow(double(rng.randf()), 1.5);
				const float draw_6 = rng.randf();
				const float draw_7 = rng.randf();
				const float draw_8 = rng.randf();
				add(Vector3(m.x, floor_y + sz * 0.3, m.z) + side * ((draw_8 - 0.5) * sg.ra), Vector3(sz, sz * (0.6 + 0.3 * draw_7), sz * (0.7 + 0.3 * draw_6)), sz * 0.45);
			}
		}
	}
}

// Sea caves (docs/ideas/rocks.md, stage 3; Moore 1954, Trenhaile, "Coastal Dynamics and Landforms"): waves quarry a
// joint or fault at the foot of a cliff over water deep enough to keep their energy (the coast layer's 0.8 to 12 m).
// The cave is short (under about 100 m), straight along its joint, widest and tallest at the mouth, floored below the
// low water so the sea runs in, often ending in a chamber where the joint crosses another; where the roof of that
// chamber is thin, a shaft breaks through to the cliff top (a blowhole).
Array CaveNetwork3D::find_sea_entrances(const Rect2 &p_rect, int p_max) const {
	Array out;
	const TerrainGenerator3D *gen = _get_generator();
	ERR_FAIL_NULL_V(gen, out);
	if (!gen->has_sea_result()) {
		return out;
	}
	const real_t sea = gen->get_sea_level();

	struct Found {
		Vector3 p, out;
		real_t score;
	};
	LocalVector<Found> found;
	RandomPCG rng(uint32_t(seed) * 2654435761u + 77u);
	auto H = [&](real_t p_x, real_t p_z) -> real_t { return gen->get_height(Vector3(p_x, 0, p_z)); };
	// Why candidates fail, for --find-caves benches (CAVE_SEA_DEBUG=1 prints it).
	int rej_low = 0, rej_flat = 0, rej_dry = 0, rej_depth = 0, rej_open = 0, rej_foot = 0, rej_back = 0;
	const bool dbg = OS::get_singleton()->get_environment("CAVE_SEA_DEBUG") == "1";
	for (real_t z = p_rect.position.y; z < p_rect.get_end().y; z += 6.0) {
		for (real_t x = p_rect.position.x; x < p_rect.get_end().x; x += 6.0) {
			const real_t h = H(x, z);
			if (!Math::is_finite(h) || h < sea + 6.0) {
				rej_low++;
				continue; // a cliff at least 6 m over the sea
			}

			const real_t e = 4.0;
			Vector3 n(H(x - e, z) - H(x + e, z), 2.0 * e, H(x, z - e) - H(x, z + e));
			if (!n.is_finite()) {
				continue;
			}
			n.normalize();
			if (n.y >= 0.85f) {
				rej_flat++;
				continue;
			}
			const Vector2 dn = Vector2(n.x, n.z).normalized();
			// Seaward from the cliff: the first point under the sea, then the depth there.
			Vector2 m(x, z);
			bool wet = false;
			for (real_t t = 0.0; t < 150.0; t += 1.0) {
				const Vector2 q = Vector2(x, z) + dn * t;
				if (H(q.x, q.y) < sea - 0.3) {
					m = q;
					wet = true;
					break;
				}
			}
			if (!wet) {
				rej_dry++;
				continue;
			}

			const Vector2 off = m + dn * 4.0;
			const real_t depth = sea - H(off.x, off.y);
			if (depth < 0.3 || depth > 30.0) {
				rej_depth++;
				continue;
			}
			// Open water out from the mouth: the first wet ground can be a pool or a scour hollow at the cliff's foot
			// with a beach standing metres high beyond it, which drew a ground slab across the mouth and kept the sea
			// out. The seabed must stay under the sea for 25 m out (no bar or berm over it).
			bool open = true;
			real_t deepest = 0.0;
			for (real_t t = 1.0; t <= 25.0 && open; t += 1.0) {
				const Vector2 q = m + dn * t;
				const real_t hq = H(q.x, q.y);
				open = hq < sea - 0.1;
				deepest = MAX(deepest, sea - hq);
			}
			// ... and deepen to the 0.8 m the waves need to keep their energy (a flat sheet a few decimetres deep is a
			// sand flat or an estuary, where no sea cave is cut).
			if (!open || deepest < 0.8) {
				rej_open++;
				continue;
			}

			// The mouth: back from the waterline to the cliff's foot, where the ground first stands 2 m over the sea.
			// The sea must reach the mouth floor: the foot stands within 8 m of the waterline and the ground between
			// stays under storm swash (sea + 1.9 m: a wave-cut notch, or the pocket beach of sand and shingle that
			// storm waves throw up into many sea cave mouths), not a dry beach well above the sea.
			Vector2 mouth = m;
			bool foot = false, swash = true;
			for (real_t t = 0.0; t < 8.0; t += 0.5) {
				const Vector2 q = m - dn * t;
				const real_t hq = H(q.x, q.y);
				if (hq > sea + 2.0) {
					foot = true;
					break;
				}
				if (hq > sea + 1.9) {
					swash = false;
					break;
				}
				mouth = q;
			}
			if (!foot || !swash) {
				if (dbg) {
					real_t gap = -1.0, hi = -1e9;
					for (real_t t = 0.0; t < 60.0; t += 0.5) {
						const real_t hq = H((m - dn * t).x, (m - dn * t).y);
						if (hq > sea + 2.0) {
							gap = t;
							break;
						}
						hi = MAX(hi, hq - sea);
					}
					if (gap >= 0.0 && gap < 20.0) {
						print_line(vformat("  sea foot near miss at (%.0f, %.0f): foot %.1f m from the waterline, ground up to %.2f m over the sea", x, z, gap, hi));
					}
				}
				rej_foot++;
				continue;
			}
			// The cliff behind must stand: within 6 to 25 m in, the ground at least 6 m over the sea and rising
			// steeply from the mouth (a cliff or a steep bluff, not a dune or a gentle slope).
			real_t best = -1e9, best_t = 0.0;
			for (real_t t = 6.0; t <= 25.0; t += 1.0) {
				const Vector2 q = mouth - dn * t;
				const real_t hq = H(q.x, q.y);
				if (hq > best) {
					best = hq;
					best_t = t;
				}
			}
			if (best < sea + 6.0 || (best - sea) / best_t < 0.35) {
				rej_back++;
				continue;
			}
			found.push_back({ Vector3(mouth.x, sea, mouth.y), Vector3(dn.x, 0, dn.y), real_t(best - sea) + real_t(4.0 * rng.randf()) });
		}
	}
	if (OS::get_singleton()->get_environment("CAVE_SEA_DEBUG") == "1") {
		print_line(vformat("find_sea_entrances: %d candidates; rejected: %d under 6 m, %d flat, %d no sea within 150 m, %d depth, %d no open sea out from the foot, %d no cliff foot at the swash, %d no cliff behind", found.size(), rej_low, rej_flat, rej_dry, rej_depth, rej_open, rej_foot, rej_back));
	}
	struct More {
		_FORCE_INLINE_ bool operator()(const Found &p_a, const Found &p_b) const { return p_a.score > p_b.score; }
	};
	found.sort_custom<More>();
	LocalVector<Vector3> taken;
	for (const Found &fd : found) {
		if (out.size() >= p_max) {
			break;
		}
		bool far = true;
		for (const Vector3 &t : taken) {
			far = far && Vector2(t.x - fd.p.x, t.z - fd.p.z).length() > 80.0f;
		}
		if (!far) {
			continue;
		}
		taken.push_back(fd.p);
		Dictionary d;
		d["position"] = fd.p;
		d["out"] = fd.out;
		out.push_back(d);
	}
	return out;
}

int CaveNetwork3D::add_sea_cave(const Vector3 &p_entrance, const Vector3 &p_out) {
	TerrainGenerator3D *gen = _get_generator();
	ERR_FAIL_NULL_V(gen, -1);
	const real_t sea = gen->has_sea_result() ? gen->get_sea_level() : p_entrance.y;
	RandomPCG rng(uint32_t(seed) * 2654435761u ^ uint32_t(int(Math::floor(p_entrance.x)) * 73856093) ^ uint32_t(int(Math::floor(p_entrance.z)) * 19349663) ^ 0x5eau);
	Cave c;
	c.sea = true;
	c.entrance = p_entrance;
	c.out = Vector3(p_out.x, 0, p_out.z).normalized();
	const Vector3 f = -c.out;
	// The joint: the facing turned by up to 15 degrees, held for the whole cave (sea caves are straight).
	const Vector3 dir = Basis(Vector3(0, 1, 0), real_t((rng.randf() - 0.5) * Math::deg_to_rad(30.0))).xform(f);
	const Vector3 side = dir.cross(Vector3(0, 1, 0)).normalized();
	const real_t length = 35.0 + 60.0 * rng.randf();
	const real_t r_mouth = 2.6 + 1.6 * rng.randf();
	c.mouth = r_mouth;
	const uint32_t ws = rng.rand();
	// The floor at the mouth: 1.5 m under the sea off a cliff in the water; level with the beach where one runs in
	// front (no step up out of the cave).
	// The beach is read just in front of the face (its berm runs up to the cliff toe), so the floor neither steps
	// down into the cave nor up out of it.
	const Vector3 front = p_entrance + c.out * 5.0;
	const real_t toe = MIN(gen->get_height(p_entrance + c.out * 2.5), gen->get_height(front) + real_t(1.5));
	const real_t mouth_floor = MAX(sea - real_t(1.5), toe - real_t(0.08)); // just under the beach: a deeper cut showed as a step-sided trench
	// The back at high water, or a little under a high beach (sand drifts in and slopes down the passage).
	const real_t back_floor = MAX(sea + real_t(0.6), mouth_floor - real_t(1.0));
	// The passage starts out in front of the face, so the toe of the cliff is cut level with the floor outside.
	real_t prev_r = r_mouth * 1.15;
	Vector3 prev = front;
	prev.y = mouth_floor + 1.25 * prev_r;
	for (real_t t = 3.0; t <= length; t += 3.0) {
		const real_t u = t / length;
		// The floor (passage line minus 1.25 r) at 1.5 m below the sea at the mouth, rising to the high water at the back;
		// a slight wander along the joint.
		const real_t r = Math::lerp(r_mouth, real_t(1.3), Math::pow(u, real_t(0.7))) * real_t(0.8 + 0.45 * TerrainErosionFilter::fbm(ws + 3u, t, 7.0, 14.0, 2));
		const real_t floor_y = Math::lerp(mouth_floor, back_floor, u * u);
		Vector3 p = p_entrance + dir * t + side * real_t((TerrainErosionFilter::fbm(ws, t, 0.0, 30.0, 2) - 0.5) * 3.0);
		p.y = floor_y + 1.25 * r;
		// Rock over the roof and to both sides: stop where it gets too thin (the cave would break out of the cliff).
		const real_t roof = p.y + 0.6 * r;
		// (Not in the first metres: the mouth is in the cliff face, under its patch.)
		const bool roof_thin = t > 6.0 && gen->get_height(p) - roof < 3.0;
		const bool side_thin = t > 10.0 && (gen->get_height(p + side * (0.75 * r + 3.0)) < roof + 2.0 || gen->get_height(p - side * (0.75 * r + 3.0)) < roof + 2.0);
		if (roof_thin || side_thin) {
			break;
		}
		Segment sg;
		sg.a = prev;
		sg.b = p;
		sg.ra = float(prev_r);
		sg.rb = float(r);
		sg.type = PASSAGE_SEA;
		c.segments.push_back(sg);
		prev = p;
		prev_r = r;
	}
	ERR_FAIL_COND_V_MSG(c.segments.size() < 3, -1, "CaveNetwork3D: too little cliff behind this sea cave mouth.");
	// A chamber at the back where the joint meets another, half the time.
	const Vector3 end = c.segments[c.segments.size() - 1].b;
	if (rng.randf() < 0.5) {
		Chamber ch;
		const real_t rx = 3.5 + 3.5 * rng.randf();
		ch.radii = Vector3(rx, MIN(rx * 0.8, MAX(gen->get_height(end) - end.y - 4.0, real_t(2.5))), rx * 0.8);
		ch.center = end + dir * (rx * 0.5);
		ch.center.y = back_floor - 0.2 + 0.55 * ch.radii.y; // the flat floor (0.55 of its height down) at the passage's back
		ch.yaw = rng.randf() * Math::TAU;
		c.chambers.push_back(ch);
		// The blowhole: where the cover over the chamber is under 25 m, a shaft up to the cliff top.
		const Vector3 top = ch.center + Vector3(0, ch.radii.y * 0.8, 0);
		const real_t ground = gen->get_height(top);
		if (ground - top.y < 25.0) {
			Segment sh;
			sh.a = top;
			sh.b = Vector3(top.x, ground + 2.0, top.z);
			sh.ra = 0.9f + 0.5f * rng.randf();
			sh.rb = sh.ra * 1.3f; // wider where it opens
			sh.type = PASSAGE_SHAFT;
			c.segments.push_back(sh);
			c.blowholes.push_back(Vector3(top.x, ground, top.z));
		}
	}
	_scatter_blocks(c, rng.rand());
	c.keys.push_back(p_entrance);
	c.bounds = AABB(p_entrance, Vector3());
	for (const Segment &sg : c.segments) {
		c.bounds.expand_to(sg.a);
		c.bounds.expand_to(sg.b);
	}
	for (const Chamber &ch : c.chambers) {
		c.bounds.expand_to(ch.center + ch.radii);
		c.bounds.expand_to(ch.center - ch.radii);
	}
	_stream_finish(true);
	streamed = false;
	_fit_patch(c);
	caves.push_back(c);
	surges_dirty = true;
	return int(caves.size()) - 1;
}

bool CaveNetwork3D::is_sea_cave(int p_cave) const {
	ERR_FAIL_INDEX_V(p_cave, int(caves.size()), false);
	return caves[p_cave].sea;
}

// ---------------------------------------------------------------------------------------------------------
// The sea in sea caves

void CaveNetwork3D::set_sea_surge(bool p_enable) {
	sea_surge = p_enable;
	surges.clear();
	surges_dirty = true;
}

void CaveNetwork3D::_surge_build() {
	surges.clear();
	surges_dirty = false;
	TerrainGenerator3D *gen = _get_generator();
	for (int ci = 0; ci < int(caves.size()); ci++) {
		const Cave &c = caves[ci];
		if (!c.sea) {
			continue;
		}
		SeaSurge sg;
		sg.cave = ci;
		sg.sea = gen && gen->has_sea_result() ? float(gen->get_sea_level()) : float(c.entrance.y);
		sg.dir = -Vector3(c.out.x, 0, c.out.z).normalized();
		// The probe: out from the mouth to the first point a metre under the still sea (the open water an ocean answers).
		sg.probe = c.entrance + c.out * 12.0;
		if (gen) {
			for (real_t d = 4.0; d <= 80.0; d += 2.0) {
				const Vector3 q = c.entrance + c.out * d;
				if (gen->get_height(q) < sg.sea - 1.0) {
					sg.probe = q;
					break;
				}
			}
		}
		sg.probe.y = sg.sea;
		float along = 0.0f;
		Vector3 last;
		auto add = [&](const Vector3 &p_axis, float p_floor, float p_roof, float p_half) {
			if (!sg.axis.is_empty()) {
				along += Vector2(p_axis.x - last.x, p_axis.z - last.z).length();
			}
			last = p_axis;
			sg.axis.push_back(p_axis);
			sg.along.push_back(along);
			sg.floor.push_back(p_floor);
			sg.roof.push_back(p_roof);
			sg.half_width.push_back(p_half);
		};
		bool first = true;
		for (const Segment &seg : c.segments) {
			if (seg.type != PASSAGE_SEA) {
				continue;
			}
			// The arch: its floor 1.25 r under the line, its crown 0.6 r over it, about 0.8 r to each wall.
			if (first) {
				add(seg.a, seg.a.y - 1.25f * seg.ra, seg.a.y + 0.6f * seg.ra, 0.8f * seg.ra);
				first = false;
			}
			add(seg.b, seg.b.y - 1.25f * seg.rb, seg.b.y + 0.6f * seg.rb, 0.8f * seg.rb);
		}
		if (sg.axis.size() < 2) {
			continue;
		}
		if (!c.chambers.is_empty()) {
			const Chamber &ch = c.chambers[c.chambers.size() - 1];
			Vector3 a = ch.center;
			const float fl = ch.center.y - 0.55f * ch.radii.y;
			a.y = fl;
			add(a, fl, ch.center.y + 0.8f * ch.radii.y, MAX(ch.radii.x, ch.radii.z));
			sg.chamber = int(sg.axis.size()) - 1;
			sg.chamber_area = float(Math::PI) * ch.radii.x * ch.radii.z;
			for (const Segment &seg : c.segments) {
				if (seg.type == PASSAGE_SHAFT) {
					sg.shaft_area = float(Math::PI) * seg.ra * seg.ra;
				}
			}
			if (!c.blowholes.is_empty()) {
				sg.blowhole = c.blowholes[0];
			}
		}
		// Lag and growth along the passage, from the still sea: the long wave's speed sqrt(g h) over the depth there,
		// Green's law (amplitude as width^-1/2 depth^-1/4) from the mouth's width and depth, and a friction decay.
		const int n = int(sg.axis.size());
		sg.amp.resize(n);
		sg.lag.resize(n);
		sg.level.resize(n);
		sg.flow.resize(n);
		const float h0 = MAX(sg.sea - sg.floor[0], 0.5f);
		const float b0 = sg.half_width[0];
		float lag = 0.0f;
		for (int i = 0; i < n; i++) {
			const float h = MAX(sg.sea - sg.floor[i], 0.5f);
			if (i > 0) {
				const float hm = MAX(sg.sea - 0.5f * (sg.floor[i] + sg.floor[i - 1]), 0.5f);
				lag += (sg.along[i] - sg.along[i - 1]) / Math::sqrt(9.81f * hm);
			}
			sg.lag[i] = lag;
			const float green = Math::sqrt(b0 / MAX(sg.half_width[i], 0.3f)) * Math::pow(h0 / h, 0.25f);
			sg.amp[i] = CLAMP(green * Math::exp(-sg.along[i] / float(surge_damping)), 0.0f, 2.5f);
			sg.level[i] = sg.sea;
			sg.flow[i] = 0.0f;
		}
		sg.history.resize(int(Math::ceil(lag / SURGE_HISTORY_STEP)) + 4);
		for (float &v : sg.history) {
			v = 0.0f;
		}
		// Where the arch begins: the first point along the axis with the ground (the cliff) over the arch's crown. Before
		// it the passage is open to the sky and the sea's own surface goes on there.
		sg.covered = 0.0f;
		if (gen) {
			sg.covered = sg.along[n - 1];
			bool found = false;
			for (int i = 1; i < n && !found; i++) {
				const float len = sg.along[i] - sg.along[i - 1];
				const int steps = MAX(1, int(Math::ceil(len / 0.25f)));
				for (int k = (i == 1 ? 0 : 1); k <= steps; k++) {
					const float t = float(k) / float(steps);
					const Vector3 p = sg.axis[i - 1].lerp(sg.axis[i], t);
					const float crown = Math::lerp(sg.roof[i - 1], sg.roof[i], t);
					if (gen->get_height(p) > crown + 0.3f) {
						sg.covered = Math::lerp(sg.along[i - 1], sg.along[i], t);
						found = true;
						break;
					}
				}
			}
		}
		sg.bounds = c.bounds.grow(2.0);
		surges.push_back(sg);
	}
}

void CaveNetwork3D::_surge_update(double p_delta) {
	if (!sea_surge) {
		return;
	}
	if (surges_dirty) {
		_surge_build();
	}
	if (surges.is_empty() || p_delta <= 0.0) {
		return;
	}
	const WorldWater *water = WorldContracts::water();
	for (SeaSurge &sg : surges) {
		// The sea at the mouth from any other producer; the still sea when none answers there.
		float h = water ? water->height_except(sg.probe, this) : -Math::INF;
		if (!Math::is_finite(h)) {
			h = sg.sea;
		}
		if (!Math::is_finite(sg.mean)) {
			sg.mean = h;
		}
		sg.mean += (h - sg.mean) * float(1.0 - Math::exp(-p_delta / 120.0));
		const float eta = h - sg.mean;
		const int hn = int(sg.history.size());
		sg.since += p_delta;
		while (sg.since >= SURGE_HISTORY_STEP) {
			sg.since -= SURGE_HISTORY_STEP;
			sg.head = (sg.head + 1) % hn;
			sg.history[sg.head] = eta;
		}
		LocalVector<float> prev_level;
		prev_level = sg.level;
		bool sealed = false;
		int seal = -1;
		for (int i = 0; i < int(sg.axis.size()); i++) {
			// The wave as it was at the mouth lag seconds ago (the newest sample is now).
			const float back = sg.lag[i] / SURGE_HISTORY_STEP;
			const int k = MIN(int(back), hn - 2);
			const float t = back - k;
			const float e0 = sg.history[(sg.head - k + 2 * hn) % hn];
			const float e1 = sg.history[(sg.head - k - 1 + 2 * hn) % hn];
			const float e = Math::lerp(e0, e1, t) * sg.amp[i];
			const float lv = sg.mean + e;
			sg.level[i] = lv;
			const float depth = lv - sg.floor[i];
			// Linear long wave: u = eta sqrt(g / h) over the mean depth, into the cave under a crest; no faster than a
			// bore runs over the water there (sqrt(g d)).
			const float mean_depth = MAX(sg.mean - sg.floor[i], 0.5f);
			const float cap = Math::sqrt(9.81f * MAX(depth, 0.0f));
			sg.flow[i] = depth > 0.05f ? CLAMP(e * Math::sqrt(9.81f / mean_depth), -cap, cap) : 0.0f;
			// Sealed where the water meets the roof under the rock (out in the open the "roof" is sky).
			if (i != sg.chamber && lv >= sg.roof[i] && sg.along[i] >= sg.covered && seal < 0) {
				sealed = true;
				seal = i;
			}
		}
		sg.sealed = sealed;
		float spout = 0.0f;
		if (sealed && sg.chamber >= 0 && sg.shaft_area > 0.0f) {
			// The air pocket behind the seal (the inner passage and the chamber) can only leave up the shaft: the air
			// speed there is the rate the water fills the pocket over the shaft's area (air taken as incompressible at
			// these speeds; the oscillating-water-column model of blowholes and wave-energy columns).
			const int n = int(sg.axis.size());
			auto wet = [&](const LocalVector<float> &p_level) {
				float v = 0.0f;
				for (int i = seal + 1; i < n; i++) {
					const float d = CLAMP(p_level[i] - sg.floor[i], 0.0f, MAX(sg.roof[i] - sg.floor[i], 0.0f));
					if (i == sg.chamber) {
						v += d * sg.chamber_area;
					} else {
						const float dl = 0.5f * (sg.along[MIN(i + 1, sg.chamber >= 0 ? sg.chamber - 1 : n - 1)] - sg.along[i - 1]);
						v += d * 2.0f * sg.half_width[i] * MAX(dl, 0.0f);
					}
				}
				return v;
			};
			const float fill = (wet(sg.level) - wet(prev_level)) / float(p_delta);
			if (fill > 0.0f) {
				spout = MIN(fill / sg.shaft_area, 60.0f);
			}
		}
		if (spout > 5.0f && sg.spout <= 5.0f) {
			emit_signal(SNAME("blowhole_spout"), sg.cave, sg.blowhole, spout);
		}
		sg.spout = spout;
	}
}

float CaveNetwork3D::contract_water_height_at(const Vector3 &p_position) const {
	float best = -Math::INF;
	for (const SeaSurge &sg : surges) {
		if (!sg.bounds.has_point(p_position) || sg.axis.size() < 2) {
			continue;
		}
		// The nearest stretch of the passage in plan.
		const Vector2 p(p_position.x, p_position.z);
		for (int i = 0; i + 1 < int(sg.axis.size()); i++) {
			const Vector2 a(sg.axis[i].x, sg.axis[i].z);
			const Vector2 b(sg.axis[i + 1].x, sg.axis[i + 1].z);
			const Vector2 ab = b - a;
			const float len2 = ab.length_squared();
			const float t = len2 > 1e-6f ? CLAMP((p - a).dot(ab) / len2, 0.0f, 1.0f) : 0.0f;
			const float hw = Math::lerp(sg.half_width[i], sg.half_width[i + 1], t);
			if (p.distance_to(a + ab * t) > hw) {
				continue;
			}
			const float roof = Math::lerp(sg.roof[i], sg.roof[i + 1], t);
			if (p_position.y > roof + 0.5f) {
				continue; // over the cave, in the rock or on the cliff top
			}
			const float lv = Math::lerp(sg.level[i], sg.level[i + 1], t);
			if (lv > Math::lerp(sg.floor[i], sg.floor[i + 1], t) + 0.01f) {
				best = MAX(best, MIN(lv, roof));
			}
		}
	}
	return best;
}

Vector3 CaveNetwork3D::contract_water_flow_at(const Vector3 &p_position) const {
	for (const SeaSurge &sg : surges) {
		if (!sg.bounds.has_point(p_position)) {
			continue;
		}
		int best = -1;
		float best_d = 1e30f;
		for (int i = 0; i < int(sg.axis.size()); i++) {
			const float d = Vector2(p_position.x - sg.axis[i].x, p_position.z - sg.axis[i].z).length() - sg.half_width[i];
			if (d < best_d) {
				best_d = d;
				best = i;
			}
		}
		if (best >= 0 && best_d < 0.0f) {
			Vector3 d = sg.dir;
			if (best + 1 < int(sg.axis.size())) {
				d = sg.axis[best + 1] - sg.axis[best];
				d.y = 0.0f;
				d = d.length_squared() > 1e-6f ? d.normalized() : sg.dir;
			}
			return d * sg.flow[best];
		}
	}
	return Vector3();
}

Dictionary CaveNetwork3D::get_sea_cave_water(int p_cave) const {
	Dictionary d;
	for (const SeaSurge &sg : surges) {
		if (sg.cave != p_cave) {
			continue;
		}
		PackedVector3Array pts;
		PackedFloat32Array hw, fl, depth;
		for (int i = 0; i < int(sg.axis.size()); i++) {
			pts.push_back(Vector3(sg.axis[i].x, sg.level[i], sg.axis[i].z));
			hw.push_back(sg.half_width[i]);
			fl.push_back(sg.flow[i]);
			depth.push_back(MAX(sg.level[i] - sg.floor[i], 0.0f));
		}
		d["points"] = pts;
		d["half_widths"] = hw;
		d["flows"] = fl;
		d["depths"] = depth;
		d["mean_level"] = sg.mean;
		d["sealed"] = sg.sealed;
		d["covered_from"] = sg.covered;
		// The sea's rms height at the mouth (over its mean) through the history the surge keeps.
		double sq = 0.0;
		for (float v : sg.history) {
			sq += double(v) * v;
		}
		d["wave_rms"] = float(Math::sqrt(sq / MAX(int(sg.history.size()), 1)));
		d["along"] = Vector<float>(sg.along);
	}
	return d;
}

Dictionary CaveNetwork3D::get_blowhole_spout(int p_cave) const {
	Dictionary d;
	for (const SeaSurge &sg : surges) {
		if (sg.cave == p_cave && sg.chamber >= 0 && sg.shaft_area > 0.0f) {
			d["position"] = sg.blowhole;
			d["speed"] = sg.spout;
			d["sealed"] = sg.sealed;
		}
	}
	return d;
}

// Where the sea's surface is cut: along each sea cave's passage, whose own water PhysXSeaCaveWater3D draws
// (docs/ideas/water.md, "Sea-cave water"). Eight floats per capsule, world space: a.x, a.z, b.x, b.z, the radius at a
// and at b (negative at a for the first of a cave: a flat cut at the arch, where the open sea goes on), and the cave
// surface's weight at a and at b, rising from 0 at the arch over the surface's fade_length (the two cross-fade there).
// The radius stays under the cave surface's width so the two overlap. Empty without that surface.
PackedFloat32Array CaveNetwork3D::get_water_clip_capsules() const {
	PackedFloat32Array out;
	Node *sw = get_sea_water_node();
	if (!sw || !sw->is_inside_tree()) {
		return out;
	}
	const float fade = MAX(float(sw->get(SNAME("fade_length"))), 0.01f);
	const float margin = 0.1f;
	auto push = [&](const Vector3 &p_a, const Vector3 &p_b, float p_ra, float p_rb, float p_la, float p_lb, bool p_flat) {
		out.push_back(p_a.x);
		out.push_back(p_a.z);
		out.push_back(p_b.x);
		out.push_back(p_b.z);
		out.push_back(p_flat ? -p_ra : p_ra);
		out.push_back(p_rb);
		out.push_back(CLAMP(p_la / fade, 0.0f, 1.0f));
		out.push_back(CLAMP(p_lb / fade, 0.0f, 1.0f));
	};
	for (const SeaSurge &sg : surges) {
		const int n = int(sg.axis.size());
		bool first = true;
		for (int i = 0; i + 1 < n; i++) {
			if (sg.along[i + 1] <= sg.covered) {
				continue;
			}
			// The first capsule starts at the arch.
			const float t = first ? CLAMP((sg.covered - sg.along[i]) / MAX(sg.along[i + 1] - sg.along[i], 1e-4f), 0.0f, 1.0f) : 0.0f;
			const Vector3 a = sg.axis[i].lerp(sg.axis[i + 1], t);
			const float ra = Math::lerp(sg.half_width[i], sg.half_width[i + 1], t) + margin;
			const float la = Math::lerp(sg.along[i], sg.along[i + 1], t) - sg.covered;
			push(a, sg.axis[i + 1], ra, sg.half_width[i + 1] + margin, la, sg.along[i + 1] - sg.covered, first);
			first = false;
		}
		if (!first) {
			// The last sample's own round end (the chamber's).
			const float r = sg.half_width[n - 1] + margin;
			const float l = sg.along[n - 1] - sg.covered;
			push(sg.axis[n - 1], sg.axis[n - 1], r, r, l, l, false);
		}
	}
	return out;
}

PackedVector3Array CaveNetwork3D::get_blowholes(int p_cave) const {
	PackedVector3Array out;
	ERR_FAIL_INDEX_V(p_cave, int(caves.size()), out);
	for (const Vector3 &b : caves[p_cave].blowholes) {
		out.push_back(b);
	}
	return out;
}

/* Meshes */

namespace {

// Value noise (smooth, cheap) for the walls' roughness.
inline float cave_hash(int p_x, int p_y, int p_z, uint32_t p_seed) {
	uint32_t h = uint32_t(p_x) * 374761393u + uint32_t(p_y) * 668265263u + uint32_t(p_z) * 2246822519u + p_seed * 3266489917u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

float cave_noise(const Vector3 &p_p, uint32_t p_seed) {
	const float fx = Math::floor(p_p.x), fy = Math::floor(p_p.y), fz = Math::floor(p_p.z);
	const int ix = int(fx), iy = int(fy), iz = int(fz);
	float tx = p_p.x - fx, ty = p_p.y - fy, tz = p_p.z - fz;
	tx = tx * tx * (3.0f - 2.0f * tx);
	ty = ty * ty * (3.0f - 2.0f * ty);
	tz = tz * tz * (3.0f - 2.0f * tz);
	float c[2][2];
	for (int z = 0; z < 2; z++) {
		for (int y = 0; y < 2; y++) {
			c[z][y] = Math::lerp(cave_hash(ix, iy + y, iz + z, p_seed), cave_hash(ix + 1, iy + y, iz + z, p_seed), tx);
		}
	}
	return Math::lerp(Math::lerp(c[0][0], c[0][1], ty), Math::lerp(c[1][0], c[1][1], ty), tz);
}

// Worley (cellular) noise: the distance to the nearest and second nearest feature points, one per unit cell.
// Dissolution scallops are such cells: dish-shaped hollows with sharp ridges between them (Curl 1974).
void cave_worley(const Vector3 &p_p, uint32_t p_seed, float &r_f1, float &r_f2) {
	const int ix = int(Math::floor(p_p.x)), iy = int(Math::floor(p_p.y)), iz = int(Math::floor(p_p.z));
	r_f1 = 9.0f;
	r_f2 = 9.0f;
	for (int z = -1; z <= 1; z++) {
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				const Vector3 f(ix + x + cave_hash(ix + x, iy + y, iz + z, p_seed), iy + y + cave_hash(ix + x, iy + y, iz + z, p_seed + 1u), iz + z + cave_hash(ix + x, iy + y, iz + z, p_seed + 2u));
				const float d = (f - p_p).length_squared();
				if (d < r_f1) {
					r_f2 = r_f1;
					r_f1 = d;
				} else if (d < r_f2) {
					r_f2 = d;
				}
			}
		}
	}
	r_f1 = Math::sqrt(r_f1);
	r_f2 = Math::sqrt(r_f2);
}

float cave_fbm(const Vector3 &p_p, uint32_t p_seed, int p_octaves) {
	float sum = 0.0f, amp = 0.5f, norm = 0.0f;
	Vector3 q = p_p;
	for (int o = 0; o < p_octaves; o++) {
		sum += amp * cave_noise(q, p_seed + uint32_t(o) * 101u);
		norm += amp;
		amp *= 0.5f;
		q = q * 2.03f + Vector3(17.1f, 3.7f, 9.3f);
	}
	return sum / norm;
}

inline real_t cave_smin(real_t a, real_t b, real_t k) {
	const real_t h = MAX(k - Math::abs(a - b), real_t(0.0)) / k;
	return MIN(a, b) - h * h * k * 0.25;
}

// 2D distance (approximate, negative inside) to an ellipse with semi-axes (p_rx, p_ry) centred at (0, p_cy).
inline real_t cave_ellipse(real_t u, real_t v, real_t p_rx, real_t p_ry, real_t p_cy) {
	const real_t x = u / p_rx, y = (v - p_cy) / p_ry;
	return (Math::sqrt(x * x + y * y) - 1.0) * MIN(p_rx, p_ry);
}

// 2D box from v0 to v1, half width hw, corners rounded by p_round.
inline real_t cave_box(real_t u, real_t v, real_t hw, real_t v0, real_t v1, real_t p_round) {
	const real_t cy = 0.5 * (v0 + v1), hh = 0.5 * (v1 - v0);
	const real_t dx = Math::abs(u) - (hw - p_round), dy = Math::abs(v - cy) - (hh - p_round);
	return Vector2(MAX(dx, real_t(0.0)), MAX(dy, real_t(0.0))).length() + MIN(MAX(dx, dy), real_t(0.0)) - p_round;
}

// A passage's cross-section by type (u across, v up from the passage line, r its half width): distance to the open
// section, negative inside, and the height of its sediment floor (a fill that levels the bottom; none in shafts).
real_t cave_profile(CaveNetwork3D::PassageType p_type, real_t u, real_t v, real_t r, real_t &r_floor) {
	switch (p_type) {
		case CaveNetwork3D::PASSAGE_ENTRANCE:
			r_floor = -0.45 * r;
			return cave_ellipse(u, v, 1.1 * r, 0.8 * r, 0.2 * r);
		case CaveNetwork3D::PASSAGE_BED:
			r_floor = -0.25 * r;
			return cave_ellipse(u, v, 1.8 * r, 0.45 * r, 0.0);
		case CaveNetwork3D::PASSAGE_KEYHOLE:
			r_floor = -1.1 * r;
			return MIN(cave_ellipse(u, v, 0.8 * r, 0.6 * r, 0.4 * r), cave_box(u, v, 0.3 * r, -1.3 * r, 0.4 * r, 0.12 * r));
		case CaveNetwork3D::PASSAGE_CANYON:
			r_floor = -1.1 * r;
			return MIN(cave_box(u, v, 0.4 * r, -1.25 * r, 1.2 * r, 0.15 * r), cave_ellipse(u, v, 0.4 * r, 0.5 * r, 1.2 * r));
		case CaveNetwork3D::PASSAGE_SHAFT:
			r_floor = -1e9;
			return Math::sqrt(u * u + v * v) - r;
		case CaveNetwork3D::PASSAGE_SEA: {
			// Cut along a joint and the beds it crosses (sea caves are joint-guided, Moore 1954): straight sides
			// stepped in and out at each bed (1.1 m), a gabled roof where blocks fell out along two joint sets, the
			// floor bare rock and boulders, no fill. The sides lean a little with the joint's dip.
			r_floor = -1.25 * r;
			// Beds of uneven thickness (0.7 to 1.5 m), each stepped out by its own amount: equal beds stood in rows
			// of identical ridges down both walls.
			const real_t t = (v + 0.37f * r) / 1.1;
			int j = int(Math::floor(t));
			auto bed_lo = [](int p_j) { return real_t(p_j) + 0.35 * (real_t(cave_hash(p_j, 0, 0, 0x5eabedu)) - 0.5); };
			if (t < bed_lo(j)) {
				j--;
			} else if (t >= bed_lo(j + 1)) {
				j++;
			}
			const real_t bed = (t - bed_lo(j)) / (bed_lo(j + 1) - bed_lo(j));
			const real_t amp = 0.18 * r * (0.3 + 1.4 * real_t(cave_hash(j, 1, 0, 0x5eabedu)));
			const real_t lip = 0.45 + 0.25 * real_t(cave_hash(j, 2, 0, 0x5eabedu)); // where the bed's soft lower part starts
			const real_t step = amp * (Math::smoothstep(real_t(0.0), real_t(0.12), bed) - Math::smoothstep(lip, real_t(lip + 0.12), bed));
			const real_t uu = u - 0.12 * v; // the joint's dip
			const real_t hw = 0.62 * r + step;
			const real_t sides = Math::abs(uu) - hw;
			const real_t bottom = -1.3 * r - v;
			const real_t gable = (v - (1.55 * r - 0.85 * Math::abs(uu))) * 0.76;
			return MAX(MAX(sides, bottom), gable);
		}
		case CaveNetwork3D::PASSAGE_TUBE:
		default:
			r_floor = -0.55 * r;
			return cave_ellipse(u, v, r, 0.75 * r, 0.0);
	}
}

// A cave stream's channel (docs/ideas/rocks.md, "Cave streams"): cut into the trench's fill, its half width a
// little under the trench's, meandering off the passage line; the same numbers carve it and lay the water in it.
// Cut no deeper than the trench under its fill (the section's floor is 0.15 r to 0.2 r below the fill).
inline real_t cave_stream_cut(real_t p_r) {
	return 0.15 * p_r; // the washed bed below the dry fill: the water (cave_stream_depth) stands well under the banks
}
inline real_t cave_stream_depth(real_t p_r) {
	return MAX(real_t(0.06), 0.08 * p_r); // of water at the middle
}

inline real_t cave_stream_half_width(CaveNetwork3D::PassageType p_type, real_t p_r) {
	return (p_type == CaveNetwork3D::PASSAGE_CANYON ? 0.36 : 0.27) * p_r; // nearly the trench (0.4 r, 0.3 r)
}

inline real_t cave_stream_u(const Vector3 &p_line, uint32_t p_seed, real_t p_half_width) {
	return 0.25 * p_half_width * 2.0 * (real_t(cave_fbm(p_line / 3.0f, p_seed + 211u, 2)) - 0.5);
}

} // namespace

// Distance to the open cave (negative inside): every passage as its section swept along it, the ends run on by half
// a width so bends close, joined with a smooth minimum; chambers as ellipsoids with a flat breakdown floor; the
// walls roughened by noise at 2.2 m and 0.7 m (dissolution hollows and spalls).
real_t CaveNetwork3D::_air(const FieldSource &p_src, const Vector3 &p_p, real_t p_cell) const {
	const real_t cell = p_cell > 0.0 ? p_cell : mesh_cell;
	real_t d = 1e9;
	real_t above_floor = 1e9; // height over the nearest floor (the fine relief leaves floors to the coarse field)
	for (const Segment *sg : p_src.segments) {
		Vector3 t = sg->b - sg->a;
		const real_t len = t.length();
		if (len < 1e-4f) {
			continue;
		}
		t /= len;
		const real_t r_end = MAX(sg->ra, sg->rb);
		const real_t l = (p_p - sg->a).dot(t);
		const real_t ext = 0.5 * r_end;
		const real_t s = l < -ext ? -ext - l : (l > len + ext ? l - len - ext : 0.0);
		const real_t lc = CLAMP(l, real_t(0.0), len);
		const Vector3 q = p_p - (sg->a + t * lc);
		Vector3 u_axis, v_axis;
		if (sg->type == PASSAGE_SHAFT || Math::abs(t.y) > 0.9f) {
			u_axis = Vector3(1, 0, 0);
			v_axis = Vector3(0, 0, 1);
			u_axis = (u_axis - t * u_axis.dot(t)).normalized();
			v_axis = t.cross(u_axis);
		} else {
			u_axis = t.cross(Vector3(0, 1, 0)).normalized();
			v_axis = u_axis.cross(t);
		}
		const real_t r = Math::lerp(real_t(sg->ra), real_t(sg->rb), lc / len);
		real_t floor_v;
		real_t dc = cave_profile(sg->type, q.dot(u_axis), q.dot(v_axis), r, floor_v);
		const real_t fill = floor_v;
		// The fill is never quite level: ripples, puddle hollows and mud banks a few decimetres high.
		// (A sea cave's floor is washed level by the swash and runs out level with the beach: ripples there cut the
		// sand at the mouth into islands with steep trenches between them.)
		floor_v += (sg->type == PASSAGE_SEA ? 0.1 : 1.0) * (0.35 * (cave_fbm(p_p / 1.6f, uint32_t(seed) + 101u, 2) - 0.5f) + 0.12 * (cave_fbm(p_p / 0.5f, uint32_t(seed) + 103u, 2) - 0.5f));
		if (sg->stream) {
			// A stream's trench: the water has washed its fill level across the floor (sand and gravel bars only
			// along its edges), a little below the dry fill.
			const real_t ch = cave_stream_half_width(sg->type, r);
			const real_t x = (q.dot(u_axis) - cave_stream_u(sg->a + t * lc, uint32_t(seed), ch)) / MAX(ch, real_t(0.05));
			const real_t w = 1.0 - Math::smoothstep(real_t(0.7), real_t(1.3), Math::abs(x));
			// The banks beside the channel never dip under the fill's level (a dip there let the water stand above
			// its banks as a slab with straight sides); the ripples and mud banks only rise.
			floor_v = Math::lerp(MAX(floor_v, fill), floor_v, Math::smoothstep(real_t(1.3), real_t(2.5), Math::abs(x)));
			floor_v = Math::lerp(floor_v, real_t(fill - cave_stream_cut(r) + 0.03 * (cave_fbm(p_p / 0.4f, uint32_t(seed) + 107u, 2) - 0.5f)), w);
		}
		// Along a stream the fill meets the walls in a bank, not a crease: sediment and spalled chips heap against
		// the wall's foot (a smooth maximum, about a third of the radius wide), so the washed floor never ends in a
		// hard line at the rock. Dry floors keep their crease (the rimstone pools measure their floors on it).
		if (sg->stream) {
			dc = -cave_smin(-dc, q.dot(v_axis) - floor_v, MAX(real_t(0.3) * r, real_t(0.15)));
		} else {
			dc = MAX(dc, floor_v - q.dot(v_axis));
		}
		const real_t ds = s > 0.0 ? (dc > 0.0 ? Math::sqrt(s * s + dc * dc) : s) : dc;
		if (ds < 1.0) {
			above_floor = MIN(above_floor, Math::abs(q.dot(v_axis) - floor_v));
		}
		d = cave_smin(d, ds, 0.8);
	}
	for (const Chamber *c : p_src.chambers) {
		const Vector3 q = Basis(Vector3(0, 1, 0), -c->yaw).xform(p_p - c->center);
		const Vector3 n = q / c->radii;
		real_t dc = (n.length() - 1.0) * MIN(c->radii.x, MIN(c->radii.y, c->radii.z));
		dc = MAX(dc, -0.55 * c->radii.y - q.y);
		if (dc < 1.0) {
			above_floor = MIN(above_floor, Math::abs(q.y + 0.55 * c->radii.y));
		}
		d = cave_smin(d, dc, 2.0);
	}
	if (roughness > 0.0 && d < 2.5) {
		const uint32_t ns = uint32_t(seed) * 2654435761u + 3u;
		d += roughness * (0.35 * (cave_fbm(p_p / 2.2f, ns, 3) - 0.5f) + 0.12 * (cave_fbm(p_p / 0.7f, ns + 7u, 2) - 0.5f));
		// Finer relief where the grid can hold it (a wavelength of at least 2.5 cells): knobs, solution pockets and
		// spall scars a decimetre or two across, then a few centimetres, so a near wall has real relief to catch a
		// lamp, not a smooth skin with a painted texture (the coarse grid keeps only the two octaves above).
		// Not on the floors: the stones and pools laid on them measure the coarse field, and a floor's own fine
		// texture is its sediment's (shader and stones).
		const real_t off_floor = Math::smoothstep(real_t(0.35), real_t(1.0), above_floor); // the banks too (spalls lie on them)
		// A refined chunk next to a coarse one fades this relief out over the last metres to their shared face (the
		// geomorphing of chunked LOD terrain: Ulrich 2002, Lengyel 2010), so both grids mesh the same surface there;
		// switched off at the face, the near grid's knobs would end in a straight seam down the wall.
		real_t fine_w = off_floor;
		if (p_src.fine_fade && fine_w > 0.0) {
			const real_t fd = 3.0; // metres
			for (int ax = 0; ax < 3; ax++) {
				if (p_src.fine_fade & (1 << (2 * ax))) {
					fine_w *= Math::smoothstep(real_t(0.0), fd, p_p[ax] - p_src.fine_lo[ax]);
				}
				if (p_src.fine_fade & (2 << (2 * ax))) {
					fine_w *= Math::smoothstep(real_t(0.0), fd, p_src.fine_hi[ax] - p_p[ax]);
				}
			}
		}
		if (cell < 0.2 && d < 0.6 && fine_w > 0.0) {
			d += fine_w * roughness * 0.05 * (cave_fbm(p_p / 0.25f, ns + 13u, 2) - 0.5f);
			if (cell < 0.07) {
				d += fine_w * roughness * 0.015 * (cave_fbm(p_p / 0.08f, ns + 17u, 2) - 0.5f);
			}
		}
		if (scallops > 0.0) {
			// Scallops: hollows 1.2 m across (the big ones of slow phreatic flow; small fast-flow scallops are below
			// the mesh cell), deepest in the middle of each cell, ridges where two cells meet.
			float f1, f2;
			cave_worley(p_p / 1.2f, ns + 11u, f1, f2);
			const float ridge = CLAMP((f2 - f1) / 0.6f, 0.0f, 1.0f);
			d -= scallops * 0.14 * ridge * (2.0f - ridge);
		}
	}
	return d;
}

// How near the fill p_p is (1 on it, 0 from 0.35 m above): where the wall's foot meets the floor, spalls fallen
// from the wall lie banked against it. The same sections and fill as _air, without its roughness.
real_t CaveNetwork3D::_wall_foot(const FieldSource &p_src, const Vector3 &p_p) const {
	real_t foot = 0.0;
	for (const Segment *sg : p_src.segments) {
		Vector3 t = sg->b - sg->a;
		const real_t len = t.length();
		if (len < 1e-4f || Math::abs(t.y) > 0.9f * len || sg->type == PASSAGE_SHAFT) {
			continue;
		}
		t /= len;
		const real_t l = (p_p - sg->a).dot(t);
		if (l < -0.5 * sg->ra || l > len + 0.5 * sg->rb) {
			continue;
		}
		const real_t lc = CLAMP(l, real_t(0.0), len);
		const Vector3 q = p_p - (sg->a + t * lc);
		const Vector3 u_axis = t.cross(Vector3(0, 1, 0)).normalized();
		const Vector3 v_axis = u_axis.cross(t);
		const real_t r = Math::lerp(real_t(sg->ra), real_t(sg->rb), lc / len);
		if (Math::abs(q.dot(u_axis)) > 1.6 * r) {
			continue;
		}
		real_t floor_v;
		cave_profile(sg->type, 0.0, 0.0, r, floor_v);
		floor_v += (sg->type == PASSAGE_SEA ? 0.1 : 1.0) * (0.35 * (cave_fbm(p_p / 1.6f, uint32_t(seed) + 101u, 2) - 0.5f) + 0.12 * (cave_fbm(p_p / 0.5f, uint32_t(seed) + 103u, 2) - 0.5f)); // as the field's floor
		const real_t h = q.dot(v_axis) - floor_v;
		if (h < -0.3) {
			continue;
		}
		foot = MAX(foot, real_t(1.0) - Math::smoothstep(real_t(0.05), real_t(0.35), h));
	}
	for (const Chamber *c : p_src.chambers) {
		const Vector3 q = Basis(Vector3(0, 1, 0), -c->yaw).xform(p_p - c->center);
		const real_t h = q.y + 0.55 * c->radii.y;
		if (h > -0.3 && (q / c->radii).length() < 1.3) {
			foot = MAX(foot, real_t(1.0) - Math::smoothstep(real_t(0.05), real_t(0.5), h));
		}
	}
	return foot;
}

// How wet a stream leaves the floor at p_p (docs/ideas/rocks.md, "Cave streams"): 1 on its bed, under the water, and
// across a margin a little wider than the water (splash, capillary rise, the last flood's film), then dry within a
// hand's width; 0 above the floor by more than the water's depth plus a few centimetres (walls stay as they are).
real_t CaveNetwork3D::_stream_wet(const FieldSource &p_src, const Vector3 &p_p) const {
	real_t wet = 0.0;
	for (const Segment *sg : p_src.segments) {
		if (!sg->stream) {
			continue;
		}
		Vector3 t = sg->b - sg->a;
		const real_t len = t.length();
		if (len < 1e-4f) {
			continue;
		}
		t /= len;
		const real_t l = (p_p - sg->a).dot(t);
		if (l < -0.5 * sg->ra || l > len + 0.5 * sg->rb) {
			continue;
		}
		const real_t lc = CLAMP(l, real_t(0.0), len);
		const Vector3 line = sg->a + t * lc;
		const Vector3 q = p_p - line;
		const Vector3 u_axis = t.cross(Vector3(0, 1, 0)).normalized();
		const Vector3 v_axis = u_axis.cross(t);
		const real_t r = Math::lerp(real_t(sg->ra), real_t(sg->rb), lc / len);
		real_t floor_v;
		cave_profile(sg->type, 0.0, 0.0, r, floor_v);
		const real_t water_v = floor_v - cave_stream_cut(r) + cave_stream_depth(r);
		if (q.dot(v_axis) > water_v + 0.08) {
			continue;
		}
		const real_t ch = cave_stream_half_width(sg->type, r);
		const real_t x = Math::abs(q.dot(u_axis) - cave_stream_u(line, uint32_t(seed), ch));
		wet = MAX(wet, real_t(1.0) - Math::smoothstep(real_t(1.05 * ch), real_t(1.05 * ch + 0.12 + 0.1 * r), x));
	}
	return wet;
}

// The rock: positive in it, below ground and outside the cave, min(f_H, f_K) with the heightfield as a distance,
// f_H = (h - y) / sqrt(1 + slope^2) as Paris et al. take it.
real_t CaveNetwork3D::_rock(const FieldSource &p_src, const TerrainGenerator3D *p_gen, const Vector3 &p_p, bool *r_ground, real_t p_cell) const {
	const real_t cave = _air(p_src, p_p, p_cell); // positive outside the cave, in the rock
	if (r_ground) {
		*r_ground = false;
	}
	// The ground everywhere (so the field is one function; the mesher keeps the ground's own quads only inside an
	// entrance patch). Far from the surface its scale does not matter.
	const real_t h = p_gen->get_height(p_p);
	real_t g = h - p_p.y;
	if (Math::abs(g) < 12.0) {
		const real_t eps = 0.5;
		const real_t hx = p_gen->get_height(p_p + Vector3(eps, 0, 0)) - p_gen->get_height(p_p - Vector3(eps, 0, 0));
		const real_t hz = p_gen->get_height(p_p + Vector3(0, 0, eps)) - p_gen->get_height(p_p - Vector3(0, 0, eps));
		const real_t sl = Math::sqrt(1.0 + (hx * hx + hz * hz) / (4.0 * eps * eps));
		g /= sl;
		// Inside an entrance patch the ground is the heightfield's own surface, flat within each of the generator's
		// cells (5 m on a 1280 m world), and a sea cave's side is cut along a joint, near a plane: where the two met
		// on a thin headland beside the arch the crest ran dead straight for fifteen metres against the sky, a dark
		// blade down the mouth. There rock ground (from 25 degrees; a beach's sand, gentler, stays smooth) takes a
		// broken crest (noise of 2.5 m amplitude over 4 m, 1.25 m over 1.6 m, and the wall's own finer octaves; at
		// 0.4 of that the crease stayed straight). It starts 2 m inside the patch's edge, past the farthest the
		// landscape's ground reaches into the patch (its hole is 1.5 m in, less half a quad), so the two never
		// interleave in the overlap, and is full 3.5 m in.
		const real_t rocky = Math::smoothstep(real_t(1.0 / Math::cos(Math::deg_to_rad(20.0))), real_t(1.0 / Math::cos(Math::deg_to_rad(32.0))), sl);
		if (rocky > 0.0 && roughness > 0.0 && Math::abs(g) < 4.0) {
			real_t w = 0.0;
			for (uint32_t pi = 0; pi < p_src.patches.size(); pi++) {
				const Vector3 d = p_p - p_src.patches[pi];
				const Vector3 o = Vector3(p_src.patch_out[pi].x, 0, p_src.patch_out[pi].z).normalized();
				const real_t along = d.x * o.x + d.z * o.z;
				const real_t lat = Math::abs(-d.x * o.z + d.z * o.x);
				const real_t e = MIN(MIN(along - p_src.patch_lo[pi], p_src.patch_hi[pi] - along), p_src.patch_r[pi] - lat);
				w = MAX(w, Math::smoothstep(real_t(2.0), real_t(3.5), e));
			}
			if (w > 0.0) {
				const uint32_t ns = uint32_t(seed) * 2654435761u + 3u;
				g += rocky * w * roughness * (2.5 * (cave_fbm(p_p / 4.0f, ns + 31u, 2) - 0.5f) + 1.25 * (cave_fbm(p_p / 1.6f, ns + 37u, 2) - 0.5f) + 0.9 * (cave_fbm(p_p / 2.2f, ns, 3) - 0.5f) + 0.3 * (cave_fbm(p_p / 0.7f, ns + 7u, 2) - 0.5f));
			}
		}
	}
	real_t f = cave;
	if (g < cave) {
		if (r_ground) {
			*r_ground = true;
		}
		f = g;
	}
	// Where a passage runs out over the ground in front of its mouth (a sea cave's floor level with the beach) the two
	// surfaces lie within centimetres of each other and the lower one wins by noise: the floor came out a speckle of
	// cave and ground quads, the two materials in jagged islands. There the side of the face decides instead: ground
	// in front of the mouth, cave floor under the overhang, the line between them wandering a metre with noise.
	if (r_ground && Math::abs(cave - g) < 0.5) {
		for (uint32_t pi = 0; pi < p_src.patches.size(); pi++) {
			const Vector3 d = p_p - p_src.patches[pi];
			const real_t reach = MAX(-p_src.patch_lo[pi], p_src.patch_hi[pi]);
			if (d.x * d.x + d.z * d.z > p_src.patch_r[pi] * p_src.patch_r[pi] + reach * reach) {
				continue;
			}
			const Vector3 o = Vector3(p_src.patch_out[pi].x, 0, p_src.patch_out[pi].z).normalized();
			const real_t along = d.x * o.x + d.z * o.z;
			const real_t wander = real_t(TerrainErosionFilter::fbm(0x5ea1u, p_p.x, p_p.z, 2.5, 2));
			*r_ground = along > wander;
			break;
		}
	}
	// Where the cave breaks out of the ground (a mouth's rim, a sea cave's cliff face) the two surfaces meet in a
	// knife edge of rock; a smooth union (polynomial smooth min, Quilez) rounds it into a worn lip over half a metre.
	const real_t kr = 0.5;
	const real_t hd = kr - Math::abs(cave - g);
	if (hd > 0.0) {
		f -= hd * hd / (4.0 * kr);
	}
	// Fallen blocks: rounded boxes added to the rock, set into the floor with a small smooth blend.
	for (const Block *bk : p_src.blocks) {
		const Vector3 q = bk->inv.xform(p_p);
		const Vector3 hs = bk->xform.basis.get_scale();
		const Vector3 d = q.abs() * hs - hs + Vector3(bk->round, bk->round, bk->round); // in metres (inv maps to unit box)
		real_t sd = Vector3(MAX(d.x, real_t(0.0)), MAX(d.y, real_t(0.0)), MAX(d.z, real_t(0.0))).length() + MIN(MAX(d.x, MAX(d.y, d.z)), real_t(0.0)) - bk->round;
		if (sd < 0.5) {
			// Broken faces: spalls and chipped edges.
			sd += 0.5 * (cave_fbm(p_p / 1.1f, uint32_t(seed) + 211u, 2) - 0.5f) + 0.14 * (cave_fbm(p_p / 0.4f, uint32_t(seed) + 213u, 2) - 0.5f);
		}
		if (-sd > f - 0.3) {
			const real_t k = 0.12;
			const real_t hh = CLAMP(0.5 + 0.5 * (-sd - f) / k, 0.0, 1.0);
			f = Math::lerp(f, -sd, hh) + k * hh * (1.0 - hh);
		}
	}
	return f;
}

real_t CaveNetwork3D::get_rock_distance(const Vector3 &p_position) const {
	FieldSource src;
	_gather(AABB(p_position - Vector3(1, 1, 1), Vector3(2, 2, 2)), src);
	const TerrainGenerator3D *gen = _get_generator();
	return gen ? _rock(src, gen, p_position) : _air(src, p_position);
}

// The field as meshed: the rock with the flowstone the formations lay round their feet (mounds, the rimstone sheet).
real_t CaveNetwork3D::get_meshed_rock_distance(const Vector3 &p_position) const {
	FieldSource src;
	const AABB box(p_position - Vector3(6, 6, 6), Vector3(12, 12, 12));
	_gather(box, src);
	const TerrainGenerator3D *gen = _get_generator();
	const real_t r = gen ? _rock(src, gen, p_position) : _air(src, p_position);
	if (!gen) {
		return r;
	}
	LocalVector<Drip> drips;
	_drips(src, gen, box, drips);
	return drips.is_empty() ? r : _flowstone(drips, p_position, r);
}

void CaveNetwork3D::_gather(const AABB &p_box, FieldSource &r_src) const {
	for (const Cave &c : caves) {
		if (!c.bounds.grow(16.0).intersects(p_box)) {
			continue;
		}
		for (const Segment &sg : c.segments) {
			const real_t r = MAX(sg.ra, sg.rb) * 2.2 + 2.0;
			AABB b(sg.a, Vector3());
			b.expand_to(sg.b);
			if (b.grow(r).intersects(p_box)) {
				r_src.segments.push_back(&sg);
			}
		}
		for (const Block &bk : c.blocks) {
			if (AABB(bk.xform.origin, Vector3()).grow(bk.xform.basis.get_scale().length() + 1.0).intersects(p_box)) {
				r_src.blocks.push_back(&bk);
			}
		}
		for (const Chamber &ch : c.chambers) {
			if (AABB(ch.center - ch.radii, ch.radii * 2.0).grow(3.0).intersects(p_box)) {
				r_src.chambers.push_back(&ch);
			}
		}
		real_t lat, lo, hi, bound;
		_patch_rect(c, lat, lo, hi, bound);
		const real_t pr = bound + 4.0;
		if (patch_radius > 0.0 && AABB(c.entrance - Vector3(pr, 60.0, pr), Vector3(2.0 * pr, 1000.0, 2.0 * pr)).intersects(p_box)) {
			r_src.patches.push_back(c.entrance);
			r_src.patch_out.push_back(c.out);
			r_src.patch_r.push_back(lat);
			r_src.patch_lo.push_back(lo);
			r_src.patch_hi.push_back(hi);
		}
	}
}

// The heights' normal over half a metre to each side. An entrance by the edge of the world reaches past it, where the
// generator has no heights (NaN): the edge's go on there.
static Vector3 cn_ground_normal(const TerrainGenerator3D *p_gen, const Vector3 &p) {
	const Rect2 world = p_gen->get_result_rect();
	const real_t e = 0.5;
	auto height = [&](real_t p_x, real_t p_z) {
		return p_gen->get_height(Vector3(CLAMP(p_x, world.position.x, world.get_end().x), p.y, CLAMP(p_z, world.position.y, world.get_end().y)));
	};
	return Vector3(height(p.x - e, p.z) - height(p.x + e, p.z), 2.0 * e, height(p.x, p.z - e) - height(p.x, p.z + e)).normalized();
}

// Surface nets (Gibson 1998, as in Lysenko's and Bartholomew's naive surface nets): the field at the corners of a
// grid of mesh_cell, one vertex per cell the surface crosses (the mean of its edge crossings), one quad per grid edge
// it crosses joining the four cells round that edge. Each chunk owns the edges that start inside it and samples one
// cell past its sides, so neighbours share their border vertices exactly. Normals from the field's gradient; quads
// facing the open side. The ground's own surface (a patch's) is a second surface, drawn with the ground material.
void CaveNetwork3D::_mesh_chunk(const Vector3i &p_key, Chunk &r_chunk, real_t p_cell, uint8_t p_fade) const {
	const TerrainGenerator3D *gen = mesh_gen;
	r_chunk.cell = p_cell;
	r_chunk.fine_fade = p_cell < mesh_cell - 1e-4 ? p_fade : 0;
	const int N = MAX(1, int(Math::round(chunk_size / p_cell)));
	const real_t c = chunk_size / real_t(N); // whole cells per chunk, so neighbours share their border samples
	const Vector3 O = Vector3(p_key) * chunk_size;
	FieldSource src;
	// A refined chunk reaches one coarse cell (and one of its own) past its sides, over its coarse neighbours' seams.
	const int P = p_cell < mesh_cell - 1e-4 ? 2 + int(Math::ceil(mesh_cell / c)) : 1;
	const real_t reach = (P + 1) * c;
	_gather(AABB(O - Vector3(reach, reach, reach), Vector3(chunk_size + 2 * reach, chunk_size + 2 * reach, chunk_size + 2 * reach)), src);
	src.fine_fade = r_chunk.fine_fade;
	src.fine_lo = O;
	src.fine_hi = O + Vector3(chunk_size, chunk_size, chunk_size);
	r_chunk.key = p_key;
	r_chunk.triangles = 0;
	r_chunk.pools.clear();
	r_chunk.rim_mesh.unref();
	if (src.segments.is_empty() && src.chambers.is_empty() && src.patches.is_empty()) {
		return;
	}
	bool has_stream = false;
	for (const Segment *sg : src.segments) {
		has_stream = has_stream || sg->stream;
	}
	// Drip points round the chunk (their flowstone reaches over its sides), found from the field alone so every chunk
	// finds the same ones.
	LocalVector<Drip> drips;
	if (speleothems > 0.0 && gen) {
		_drips(src, gen, AABB(O, Vector3(chunk_size, chunk_size, chunk_size)).grow(2.0), drips);
	}
	const int S = N + 2 * P + 1; // samples from -P to N + P
	auto sidx = [S, P](int x, int y, int z) { return ((z + P) * S + (y + P)) * S + (x + P); };
	// Sample and vertex positions from whole cell indices across the world (the key times N plus the local index), not
	// from the chunk's corner plus the local offset: N * c is not exactly chunk_size in floating point, so two
	// neighbours could sample their shared border a hair apart and their border vertices not quite meet.
	const Vector3i K = p_key * N;
	auto sample = [&](int x, int y, int z, bool *r_gr) {
		const Vector3 q = Vector3(K + Vector3i(x, y, z)) * c;
		float v = float(gen ? _rock(src, gen, q, r_gr, c) : _air(src, q, c));
		if (!drips.is_empty()) {
			v = float(_flowstone(drips, q, v));
		}
		return v;
	};
	LocalVector<float> f;
	LocalVector<uint8_t> ground;
	f.resize(S * S * S);
	ground.resize(S * S * S);
	if (c >= 0.2) {
		for (int z = -P; z <= N + P; z++) {
			for (int y = -P; y <= N + P; y++) {
				for (int x = -P; x <= N + P; x++) {
					bool gr = false;
					f[sidx(x, y, z)] = sample(x, y, z, &gr);
					ground[sidx(x, y, z)] = gr ? 1 : 0;
				}
			}
		}
	} else {
		// A fine grid is sampled sparsely (as in adaptive surface extraction, Kobbelt et al. 2001): a lattice every
		// B samples first; a block whose eight corners are all on one side and further from the surface than the
		// field can turn in it is filled by interpolation (no surface crosses it), the rest are sampled in full. Full
		// blocks go first, so the samples on a shared face are always real ones.
		const int B = 4;
		const int L = (S - 1 + B - 1) / B + 1; // lattice points per axis (the last may lie past the samples)
		auto lidx = [L](int i, int j, int k) { return (k * L + j) * L + i; };
		LocalVector<float> lf;
		LocalVector<uint8_t> lg;
		lf.resize(L * L * L);
		lg.resize(L * L * L);
		for (int k = 0; k < L; k++) {
			for (int j = 0; j < L; j++) {
				for (int i = 0; i < L; i++) {
					bool gr = false;
					lf[lidx(i, j, k)] = sample(-P + i * B, -P + j * B, -P + k * B, &gr);
					lg[lidx(i, j, k)] = gr ? 1 : 0;
				}
			}
		}
		LocalVector<uint8_t> done;
		done.resize(S * S * S);
		memset(done.ptr(), 0, done.size());
		const float margin = float(2.0 * B * c * Math::sqrt(3.0) + 0.15); // the field's slope stays under 2
		LocalVector<uint8_t> full;
		full.resize((L - 1) * (L - 1) * (L - 1));
		for (int pass = 0; pass < 2; pass++) {
			for (int k = 0; k < L - 1; k++) {
				for (int j = 0; j < L - 1; j++) {
					for (int i = 0; i < L - 1; i++) {
						const int bi = (k * (L - 1) + j) * (L - 1) + i;
						float cv[8];
						int pos = 0, gsum = 0;
						float mn = 1e9f;
						for (int q = 0; q < 8; q++) {
							const int li = lidx(i + ((q >> 0) & 1), j + ((q >> 1) & 1), k + ((q >> 2) & 1));
							cv[q] = lf[li];
							gsum += lg[li];
							pos += cv[q] > 0.0f ? 1 : 0;
							mn = MIN(mn, Math::abs(cv[q]));
						}
						if (pass == 0) {
							full[bi] = (pos != 0 && pos != 8) || mn < margin ? 1 : 0;
						}
						if (int(full[bi]) != 1 - pass) {
							continue;
						}
						const int x0 = -P + i * B, y0 = -P + j * B, z0 = -P + k * B;
						for (int z = z0; z <= MIN(z0 + B, N + P); z++) {
							for (int y = y0; y <= MIN(y0 + B, N + P); y++) {
								for (int x = x0; x <= MIN(x0 + B, N + P); x++) {
									const int si = sidx(x, y, z);
									if (done[si]) {
										continue;
									}
									done[si] = 1;
									if (pass == 0) {
										bool gr = false;
										f[si] = sample(x, y, z, &gr);
										ground[si] = gr ? 1 : 0;
									} else {
										const float tx = float(x - x0) / B, ty = float(y - y0) / B, tz = float(z - z0) / B;
										const float a = Math::lerp(Math::lerp(cv[0], cv[1], tx), Math::lerp(cv[2], cv[3], tx), ty);
										const float b = Math::lerp(Math::lerp(cv[4], cv[5], tx), Math::lerp(cv[6], cv[7], tx), ty);
										f[si] = Math::lerp(a, b, tz);
										ground[si] = gsum >= 4 ? 1 : 0;
									}
								}
							}
						}
					}
				}
			}
		}
	}
	bool any_pos = false, any_neg = false;
	for (uint32_t i = 0; i < f.size(); i++) {
		any_pos = any_pos || f[i] > 0.0f;
		any_neg = any_neg || f[i] <= 0.0f;
	}
	if (!any_pos || !any_neg) {
		return;
	}
	// Cells from -P to N + P - 1, one vertex where the sign changes.
	const int C = N + 2 * P;
	auto cidx = [C, P](int x, int y, int z) { return ((z + P) * C + (y + P)) * C + (x + P); };
	LocalVector<int> cell_vertex;
	cell_vertex.resize(C * C * C);
	LocalVector<Vector3> verts;
	LocalVector<uint8_t> vert_ground;
	static const int corner[8][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 0, 0, 1 }, { 1, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 } };
	static const int edges[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
	for (int z = -P; z <= N + P - 1; z++) {
		for (int y = -P; y <= N + P - 1; y++) {
			for (int x = -P; x <= N + P - 1; x++) {
				float v[8];
				int pos = 0, gr = 0;
				for (int k = 0; k < 8; k++) {
					const int si = sidx(x + corner[k][0], y + corner[k][1], z + corner[k][2]);
					v[k] = f[si];
					pos += v[k] > 0.0f ? 1 : 0;
					gr += ground[si];
				}
				if (pos == 0 || pos == 8) {
					cell_vertex[cidx(x, y, z)] = -1;
					continue;
				}
				Vector3 sum;
				int n = 0;
				for (int e = 0; e < 12; e++) {
					const float a = v[edges[e][0]], b = v[edges[e][1]];
					if ((a > 0.0f) == (b > 0.0f)) {
						continue;
					}
					const float t = a / (a - b);
					const Vector3 pa(corner[edges[e][0]][0], corner[edges[e][0]][1], corner[edges[e][0]][2]);
					const Vector3 pb(corner[edges[e][1]][0], corner[edges[e][1]][1], corner[edges[e][1]][2]);
					sum += pa.lerp(pb, t);
					n++;
				}
				cell_vertex[cidx(x, y, z)] = int(verts.size());
				verts.push_back((Vector3(K + Vector3i(x, y, z)) + sum / real_t(n)) * c);
				vert_ground.push_back(gr >= 4 ? 1 : 0);
			}
		}
	}
	// The cave's ground near the landscape's hole edge tucks 4 cm into the rock: the landscape (and over a beach the
	// GroundSurface3D patch) draws the same heights over the overlap band, and the two, tessellated apart, would
	// z-fight there. Inside the hole proper (2 m in from the patch's edge, past the landscape's half quad) it stays.
	if (gen && !src.patches.is_empty()) {
		for (uint32_t i = 0; i < verts.size(); i++) {
			if (!vert_ground[i]) {
				continue;
			}
			real_t e = -1e9;
			for (uint32_t pi = 0; pi < src.patches.size(); pi++) {
				const Vector3 d = verts[i] - src.patches[pi];
				const Vector3 o = Vector3(src.patch_out[pi].x, 0, src.patch_out[pi].z).normalized();
				const real_t along = d.x * o.x + d.z * o.z;
				const real_t lat = Math::abs(-d.x * o.z + d.z * o.x);
				e = MAX(e, MIN(MIN(along - src.patch_lo[pi], src.patch_hi[pi] - along), src.patch_r[pi] - lat));
			}
			if (e < -0.5 || e >= 2.0) {
				continue;
			}
			const Vector3 &v = verts[i];
			verts[i] -= cn_ground_normal(gen, v) * (0.04 * (1.0 - Math::smoothstep(real_t(1.5), real_t(2.0), e)));
		}
	}
	// Quads on the edges this chunk owns (start sample in 0..N-1 on all three axes; a refined chunk also the P - 1
	// past each side, its overlap).
	LocalVector<int> tris[2]; // 0 walls, 1 ground
	const int e0 = 1 - P, e1 = N + P - 1;
	for (int z = e0; z < e1; z++) {
		for (int y = e0; y < e1; y++) {
			for (int x = e0; x < e1; x++) {
				const float a = f[sidx(x, y, z)];
				for (int axis = 0; axis < 3; axis++) {
					const int bx = x + (axis == 0), by = y + (axis == 1), bz = z + (axis == 2);
					const float b = f[sidx(bx, by, bz)];
					if ((a > 0.0f) == (b > 0.0f)) {
						continue;
					}
					// The four cells round the edge.
					int q[4];
					if (axis == 0) {
						q[0] = cidx(x, y - 1, z - 1);
						q[1] = cidx(x, y, z - 1);
						q[2] = cidx(x, y, z);
						q[3] = cidx(x, y - 1, z);
					} else if (axis == 1) {
						q[0] = cidx(x - 1, y, z - 1);
						q[1] = cidx(x - 1, y, z);
						q[2] = cidx(x, y, z);
						q[3] = cidx(x, y, z - 1);
					} else {
						q[0] = cidx(x - 1, y - 1, z);
						q[1] = cidx(x, y - 1, z);
						q[2] = cidx(x, y, z);
						q[3] = cidx(x - 1, y, z);
					}
					int vi[4];
					bool ok = true;
					for (int k = 0; k < 4; k++) {
						vi[k] = cell_vertex[q[k]];
						ok = ok && vi[k] >= 0;
					}
					if (!ok) {
						continue;
					}
					// Ground quads outside the patch radius are the landscape's to draw.
					int gq = 0;
					for (int k = 0; k < 4; k++) {
						gq += vert_ground[vi[k]];
					}
					bool is_ground = gq >= 2; // a mixed quad on the seam goes to the ground, so the seam has no wall-coloured teeth
					if (is_ground) {
						// The patch is a rectangle along the entrance's facing, the landscape's hole the same rectangle 1.5 m
						// smaller. The landscape drops each quad whose centre is in the hole, so its edge stands within half
						// a quad (1 m to 2 m in from the patch's edge, more on its coarser levels). The cave's ground draws
						// from 0.5 m in, so the two overlap; where they do it is tucked under (the push above).
						const real_t band = 0.5;
						bool inside = false;
						for (uint32_t pi = 0; pi < src.patches.size() && !inside; pi++) {
							const Vector3 d = verts[vi[0]] - src.patches[pi];
							const Vector3 o = Vector3(src.patch_out[pi].x, 0, src.patch_out[pi].z).normalized();
							const real_t along = d.x * o.x + d.z * o.z;
							inside = along > src.patch_lo[pi] + band && along < src.patch_hi[pi] - band && Math::abs(-d.x * o.z + d.z * o.x) < src.patch_r[pi] - band;
						}
						if (!inside) {
							continue;
						}
					}
					// Front faces are clockwise in Godot: (v1 - v0) x (v2 - v0) then points away from the viewer, into
					// the rock, the way the field rises (from b to a when a is the rock side).
					Vector3 into = Vector3(axis == 0, axis == 1, axis == 2) * (a > 0.0f ? -1.0f : 1.0f);
					// The quad's orientation from its whole outline (Newell), so a folded quad cannot flip it; then the
					// diagonal whose two triangles both face the open side, the shorter if both do (a fold split the
					// wrong way leaves one triangle facing the rock, culled: a sliver of sky through the wall).
					const Vector3 q0 = verts[vi[0]];
					const Vector3 nq = (verts[vi[1]] - q0).cross(verts[vi[2]] - q0) + (verts[vi[2]] - q0).cross(verts[vi[3]] - q0);
					if (nq.dot(into) < 0.0f) {
						SWAP(vi[1], vi[3]);
					}
					if (is_ground && gen) {
						// A ground quad must face the way the ground does. Where a passage breaks out of a cliff the two
						// surfaces cross back and forth along the seam with the wall's relief, and quads of the crease
						// flagged as ground faced along the wall instead: drawn with the ground's material and its own
						// normal from the heights, they showed as dark ragged flaps along an arch's edge against the
						// sky. They are wall, so they take the wall's material.
						const Vector3 qc = (verts[vi[0]] + verts[vi[1]] + verts[vi[2]] + verts[vi[3]]) * 0.25f;
						const Vector3 outq = -(nq.dot(into) < 0.0f ? -nq : nq).normalized();
						if (outq.dot(cn_ground_normal(gen, qc)) < 0.6f) {
							is_ground = false;
						}
					}
					const Vector3 &p0 = verts[vi[0]], &p1 = verts[vi[1]], &p2 = verts[vi[2]], &p3 = verts[vi[3]];
					auto faces = [&into](const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) { return (p_b - p_a).cross(p_c - p_a).dot(into) > 0.0f; };
					const bool d02 = faces(p0, p1, p2) && faces(p0, p2, p3);
					const bool d13 = faces(p1, p2, p3) && faces(p1, p3, p0);
					const bool use13 = d02 != d13 ? d13 : p1.distance_squared_to(p3) < p0.distance_squared_to(p2);
					LocalVector<int> &out = tris[is_ground ? 1 : 0];
					const int o = use13 ? 1 : 0;
					out.push_back(vi[o]);
					out.push_back(vi[o + 1]);
					out.push_back(vi[(o + 2) % 4]);
					out.push_back(vi[o]);
					out.push_back(vi[(o + 2) % 4]);
					out.push_back(vi[(o + 3) % 4]);
				}
			}
		}
	}
	if (tris[0].is_empty() && tris[1].is_empty()) {
		return;
	}
	// Rimstone dams and pools below the standing formations this chunk owns.
	if (!drips.is_empty()) {
		_rimstone(drips, O, chunk_size, r_chunk);
	}
	// The floor is shaped for every pool that reaches it, not only this chunk's own: a cascade owned by the chunk next
	// door (its formation's foot there) can spread its water over this one's floor. Those are found again from the
	// field over a margin round the chunk (the same pools, as every chunk finds the same drips).
	LocalVector<RimPool> shape_pools;
	for (const RimPool &pl : r_chunk.pools) {
		shape_pools.push_back(pl);
	}
	if (rimstone > 0.0 && gen && speleothems > 0.0) {
		const real_t mg = 4.0;
		const AABB wide(O - Vector3(mg, mg, mg), Vector3(chunk_size + 2 * mg, chunk_size + 2 * mg, chunk_size + 2 * mg));
		FieldSource src_w;
		_gather(wide.grow(2 * c), src_w);
		LocalVector<Drip> drips_w;
		_drips(src_w, gen, wide.grow(2.0), drips_w);
		if (!drips_w.is_empty()) {
			Chunk around;
			_rimstone(drips_w, wide.position, wide.size.x, around);
			const AABB own(O, Vector3(chunk_size, chunk_size, chunk_size));
			for (const RimPool &pl : around.pools) {
				// Not this chunk's own (those are in already), and near enough to touch its floor.
				bool dup = false;
				for (const RimPool &op : r_chunk.pools) {
					dup = dup || op.center.distance_squared_to(pl.center) < 1e-6f;
				}
				real_t rmax = 0.0;
				for (const Vector2 &o : pl.outline) {
					rmax = MAX(rmax, o.length());
				}
				if (!dup && own.grow(rmax + 1.5 * mesh_cell).has_point(pl.center)) {
					shape_pools.push_back(pl);
				}
			}
		}
	}
	// The pools' basins in the drawn floor: a mesh cell (0.3 m) is as wide as many pools, so the triangles from the
	// floor round a pool would span it and bury the water sheet. Inside each outline the floor goes down to a bowl
	// from the pool's depth at its middle to just under the level at its rim, and for a cell and a half outside it
	// rises as a bank from the level, so every triangle under the water lies below it.
	auto reach_of = [](const RimPool &p_pl, const Vector2 &p_rel) {
		const int nr = p_pl.outline.size();
		const real_t ang = Math::fposmod(real_t(Math::atan2(p_rel.y, p_rel.x)), real_t(Math::TAU)) / Math::TAU * nr;
		const int k0 = int(ang) % nr, k1 = (k0 + 1) % nr;
		return MAX(Math::lerp(p_pl.outline[k0].length(), p_pl.outline[k1].length(), ang - Math::floor(ang)), real_t(0.05));
	};
	// Whether p_v lies under (inside the outline of) a pool standing higher than p_level: a lower pool's bowl must
	// not dig the floor out from under a higher pool's water.
	auto under_higher = [&](const Vector3 &p_v, real_t p_level) {
		for (const RimPool &hp : shape_pools) {
			if (hp.outline.size() < 3 || hp.center.y <= p_level + 0.002) {
				continue;
			}
			const Vector2 rel(p_v.x - hp.center.x, p_v.z - hp.center.z);
			if (rel.length() <= reach_of(hp, rel) + 1.5 * mesh_cell) {
				return true;
			}
		}
		return false;
	};
	for (const RimPool &pl : shape_pools) {
		const int nr = pl.outline.size();
		if (nr < 3) {
			continue;
		}
		const real_t bank = 1.5 * mesh_cell;
		for (uint32_t i = 0; i < verts.size(); i++) {
			Vector3 &v = verts[i];
			if (v.y > pl.center.y + 0.5 || v.y < pl.center.y - 0.6) {
				continue;
			}
			const Vector2 rel(v.x - pl.center.x, v.z - pl.center.z);
			// The outline's reach in this direction (its rays are evenly spaced round the centre).
			const real_t ang = Math::fposmod(real_t(Math::atan2(rel.y, rel.x)), real_t(Math::TAU)) / Math::TAU * nr;
			const int k0 = int(ang) % nr, k1 = (k0 + 1) % nr;
			const real_t reach = MAX(Math::lerp(pl.outline[k0].length(), pl.outline[k1].length(), ang - Math::floor(ang)), real_t(0.05));
			const real_t d = rel.length();
			if (d > reach + bank) {
				continue;
			}
			if (under_higher(v, pl.center.y)) {
				continue;
			}
			real_t bed;
			if (d <= reach) {
				const real_t sr = d / reach;
				bed = pl.center.y - MAX(real_t(0.012), pl.depth * (1.0 - sr * sr));
			} else {
				bed = pl.center.y - 0.012 + 0.6 * (d - reach);
			}
			v.y = MIN(v.y, bed);
		}
	}
	// Inside a pool (under its water, inside its outline): the floor is lined with calcite. Round the pool the floor is
	// flowstone too, fading out over 0.45 m: the spill over each dam coats the floor below it, and the cascade's pools
	// sit in one calcite sheet, so the dams rise out of the floor rather than stand on a different ground (Hammer et al.
	// 2007: the terraces are one deposit).
	auto in_pool = [&](const Vector3 &p) -> real_t {
		real_t w = 0.0;
		for (const RimPool &pl : shape_pools) {
			if (p.y > pl.center.y + 0.3 || p.y < pl.center.y - 0.6) {
				continue;
			}
			const Vector2 rel(p.x - pl.center.x, p.z - pl.center.z);
			const Vector<Vector2> ol = Vector<Vector2>(pl.outline);
			if (p.y <= pl.center.y + 0.04 && Geometry2D::is_point_in_polygon(rel, ol)) {
				return 1.0;
			}
			real_t dmin = 1e9;
			for (int i = 0; i < ol.size(); i++) {
				dmin = MIN(dmin, Geometry2D::get_closest_point_to_segment(rel, ol[i], ol[(i + 1) % ol.size()]).distance_to(rel));
			}
			w = MAX(w, real_t(1.0) - Math::smoothstep(real_t(0.0), real_t(0.45), dmin));
		}
		return w;
	};
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	for (int sfc = 0; sfc < 2; sfc++) {
		if (tris[sfc].is_empty()) {
			continue;
		}
		// Compact this surface's vertices; normals from the field's gradient (toward the open side).
		HashMap<int, int> remap;
		PackedVector3Array pv, pn;
		PackedColorArray pc;
		PackedInt32Array pi;
		for (int vi : tris[sfc]) {
			int *m = remap.getptr(vi);
			if (!m) {
				const Vector3 p = verts[vi];
				const real_t e = 0.5 * c;
				auto F = [&](const Vector3 &q) {
					const real_t r = gen ? _rock(src, gen, q, nullptr, c) : _air(src, q, c);
					return drips.is_empty() ? r : _flowstone(drips, q, r);
				};
				Vector3 g(F(p + Vector3(e, 0, 0)) - F(p - Vector3(e, 0, 0)), F(p + Vector3(0, e, 0)) - F(p - Vector3(0, e, 0)), F(p + Vector3(0, 0, e)) - F(p - Vector3(0, 0, e)));
				Vector3 n = -g;
				n = n.length_squared() > 1e-12f ? n.normalized() : Vector3(0, 1, 0);
				remap.insert(vi, pv.size());
				pv.push_back(p);
				pn.push_back(n);
				// Red: how much flowstone coats it (the wall shader turns it to wet calcite).
				real_t fw = 0.0;
				if (!drips.is_empty()) {
					_flowstone(drips, p, 0.0, &fw);
				}
				if (!shape_pools.is_empty()) {
					fw = MAX(fw, in_pool(p));
				}
				// Green: the stream's wet bed and margin.
				// Blue: the foot of the wall, a few decimetres over the fill (the shader's bank of spalls).
				// Alpha: how much of the sky's light reaches here (the raster has no occlusion for it this deep: up-facing
				// floors far inside lit up as if under the open sky). Falls off with the distance to the nearest opening,
				// the daylight zone a few passage widths in (the twilight zone beyond it).
				real_t sky = 0.0;
				for (const Cave &cv : caves) {
					sky = MAX(sky, real_t(1.0) - Math::smoothstep(real_t(3.0), real_t(22.0), p.distance_to(cv.entrance)));
					for (const Vector3 &bh : cv.blowholes) {
						sky = MAX(sky, real_t(1.0) - Math::smoothstep(real_t(2.0), real_t(10.0), p.distance_to(bh)));
					}
				}
				pc.push_back(Color(fw, has_stream ? _stream_wet(src, p) : 0.0, _wall_foot(src, p), sky));
				pi.push_back(pv.size() - 1);
			} else {
				pi.push_back(*m);
			}
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = pv;
		arrays[Mesh::ARRAY_NORMAL] = pn;
		arrays[Mesh::ARRAY_COLOR] = pc;
		arrays[Mesh::ARRAY_INDEX] = pi;
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		mesh->surface_set_name(mesh->get_surface_count() - 1, sfc == 0 ? "walls" : "ground");
		r_chunk.triangles += pi.size() / 3;
	}
	r_chunk.mesh = mesh;
	// The formations of the drip points this chunk owns (by their roof, or their foot for standing ones alone).
	const AABB own(O, Vector3(chunk_size, chunk_size, chunk_size));
	auto owns = [&](const Vector3 &q) { return q.x >= O.x && q.y >= O.y && q.z >= O.z && q.x < own.get_end().x && q.y < own.get_end().y && q.z < own.get_end().z; };
	for (const Drip &d : drips) {
		const int vk = d.variant;
		const Basis spin(Vector3(0, 1, 0), d.yaw);
		if (d.kind == SPEL_COLUMN) {
			if (owns(d.foot)) {
				r_chunk.spel[SPEL_COLUMN * SPEL_VARIANTS + vk].push_back(Transform3D(spin.scaled(Vector3(d.rad, d.gap + 0.3, d.rad)), d.foot - Vector3(0, 0.15, 0)));
			}
			continue;
		}
		if (owns(d.roof)) {
			if (d.kind == SPEL_CURTAIN) {
				// x along the run, y down, z the sheet's thickness (baked in the mesh).
				const Vector3 x = d.along * d.rad, z = d.along.cross(Vector3(0, 1, 0)).normalized();
				r_chunk.spel[SPEL_CURTAIN * SPEL_VARIANTS + vk].push_back(Transform3D(Basis(x, Vector3(0, d.len + 0.15, 0), z), d.roof + Vector3(0, 0.15, 0)));
			} else {
				r_chunk.spel[SPEL_STALACTITE * SPEL_VARIANTS + vk].push_back(Transform3D(spin.scaled(Vector3(d.rad, d.len + 0.12, d.rad)), d.roof + Vector3(0, 0.12, 0)));
			}
		}
		if (d.mite > 0.0 && owns(d.foot)) {
			r_chunk.spel[SPEL_STALAGMITE * SPEL_VARIANTS + (vk + 1) % SPEL_VARIANTS].push_back(Transform3D(Basis(Vector3(0, 1, 0), d.yaw + 1.7).scaled(Vector3(d.mrad, d.mite + 0.12, d.mrad)), d.foot - Vector3(0, 0.12, 0)));
		}
	}
}

// Speleothems (docs/ideas/rocks.md, stage 3; the placement rule of Franke and Müller 2022): calcite is laid down
// where water seeping through the roof drips into air. Candidate drip points sit on a jittered 0.6 m grid, more of
// them along joint lines (seepage follows the cracks, so formations stand in rows and curtains), and more where the
// cover is thin. Each column of the grid is walked down on a fixed global step to find its roofs, so every chunk
// finds the same points. A roof needs a free fall under it and darkness (none in the first metres from an entrance,
// nor in sea caves). Under a level roof hangs a stalactite, usually with a stalagmite where the drop lands, or a
// column where the two would meet; under an inclined roof the water trickles along it and builds a curtain.
void CaveNetwork3D::_drips(const FieldSource &p_src, const TerrainGenerator3D *p_gen, const AABB &p_box, LocalVector<Drip> &r_drips) const {
	auto F = [&](const Vector3 &q) { return _rock(p_src, p_gen, q); };
	const uint32_t ns = uint32_t(seed) * 2246822519u + 29u;
	const real_t cell = 0.6, step = 0.2;
	const real_t ja = cave_hash(1, 2, 3, ns) * Math::PI;
	const Vector2 jn(Math::cos(ja), Math::sin(ja)); // across the joint lines
	const int x0 = int(Math::floor(p_box.position.x / cell)), x1 = int(Math::floor(p_box.get_end().x / cell));
	const int z0 = int(Math::floor(p_box.position.z / cell)), z1 = int(Math::floor(p_box.get_end().z / cell));
	const int y0 = int(Math::floor(p_box.position.y / step)), y1 = int(Math::ceil(p_box.get_end().y / step));
	for (int iz = z0; iz <= z1; iz++) {
		for (int ix = x0; ix <= x1; ix++) {
			const real_t px = (ix + cave_hash(ix, 0, iz, ns + 4u)) * cell, pz = (iz + cave_hash(ix, 0, iz, ns + 5u)) * cell;
			// Joint lines 3.5 m apart, broken into lengths by noise: most drips fall on them.
			const real_t across = (px * jn.x + pz * jn.y) / 3.5;
			const real_t line = Math::pow(Math::abs(Math::cos(across * Math::PI)), 10.0) * (cave_fbm(Vector3(px, 0, pz) / 6.0f, ns + 6u, 2) > 0.45f ? 1.0 : 0.0);
			// Chambers are the most decorated (big roofs, slow seepage over a wide area): twice the density.
			bool in_chamber = false;
			for (const Chamber *ch : p_src.chambers) {
				const Vector3 q = Basis(Vector3(0, 1, 0), -ch->yaw).xform(Vector3(px, ch->center.y, pz) - ch->center);
				in_chamber = in_chamber || Vector2(q.x / ch->radii.x, q.z / ch->radii.z).length_squared() < 1.0f;
			}
			const real_t dens = MIN(0.45 * speleothems * (0.2 + 1.8 * line) * (in_chamber ? 2.0 : 1.0), 0.9);
			const float pick = cave_hash(ix, 1, iz, ns);
			if (pick > dens) {
				continue;
			}
			if (px < p_box.position.x || px >= p_box.get_end().x || pz < p_box.position.z || pz >= p_box.get_end().z) {
				continue;
			}
			bool rock_above = F(Vector3(px, (y1 + 1) * step, pz)) > 0.0;
			for (int iy = y1; iy >= y0; iy--) {
				const Vector3 q(px, iy * step, pz);
				const bool rock = F(q) > 0.0;
				if (rock_above && !rock) {
					// A roof between iy and iy + 1: refine it.
					real_t lo = iy * step, hi = (iy + 1) * step;
					for (int k = 0; k < 6; k++) {
						const real_t mid = 0.5 * (lo + hi);
						(F(Vector3(px, mid, pz)) > 0.0 ? hi : lo) = mid;
					}
					const Vector3 roof(px, 0.5 * (lo + hi), pz);
					const real_t e = 0.15;
					Vector3 n(F(roof - Vector3(e, 0, 0)) - F(roof + Vector3(e, 0, 0)), F(roof - Vector3(0, e, 0)) - F(roof + Vector3(0, e, 0)), F(roof - Vector3(0, 0, e)) - F(roof + Vector3(0, 0, e)));
					n = n.length_squared() > 1e-12f ? n.normalized() : Vector3(0, -1, 0); // toward the air
					const real_t cover = p_gen->get_height(roof) - roof.y;
					const real_t seep = CLAMP(1.15 - cover / 45.0, 0.2, 1.0);
					bool dark = true;
					for (const Cave &cv : caves) {
						dark = dark && cv.entrance.distance_to(roof) > 14.0 && !(cv.sea && cv.bounds.grow(2.0).has_point(roof));
					}
					const int iyk = int(Math::floor(roof.y * 2.0));
					if (dark && n.y < -0.45f && cave_hash(ix, iyk, iz, ns + 9u) < seep) {
						real_t gap = 0.0;
						for (real_t dy = 0.1; dy < 16.0; dy += 0.1) {
							if (F(roof - Vector3(0, dy, 0)) > 0.0) {
								gap = dy;
								break;
							}
						}
						if (gap >= 0.6) {
							const float r1 = cave_hash(ix, iyk, iz, ns + 1u), r2 = cave_hash(ix, iyk, iz, ns + 2u), r3 = cave_hash(ix, iyk, iz, ns + 3u);
							Drip d;
							d.roof = roof;
							d.foot = roof - Vector3(0, gap, 0);
							d.gap = gap;
							d.yaw = r3 * Math::TAU;
							d.variant = int(cave_hash(ix, iyk, iz, ns + 7u) * float(int(SPEL_VARIANTS))) % SPEL_VARIANTS;
							// Lengths follow a power law (many short, few long), as surveys of stalactite populations find.
							d.len = MIN(0.15 + 1.8 * Math::pow(r1, 2.0f), 0.55 * gap);
							d.mite = r2 < 0.7f ? MIN(0.12 + 1.4 * Math::pow(r2 / 0.7f, 1.6f), 0.45 * gap) : 0.0;
							if (n.y > -0.85f) {
								// An inclined roof: a curtain along its fall line, 0.6 to 2.5 m long.
								d.kind = SPEL_CURTAIN;
								d.along = Vector3(n.x, 0, n.z).normalized();
								d.rad = 0.6 + 1.9 * r3;
								d.len = MIN(0.2 + 0.9 * Math::pow(r1, 1.5f), 0.5 * gap);
								d.mite = 0.0;
							} else if (d.mite > 0.0 && d.len + d.mite > 0.8 * gap && gap < 6.0) {
								d.kind = SPEL_COLUMN;
								d.rad = 0.14 + 0.2 * r2 + 0.04 * gap;
							} else {
								d.kind = SPEL_STALACTITE;
								d.rad = 0.04 + 0.13 * d.len; // a base about a sixth of the length, wider with age
								d.mrad = 0.08 + 0.17 * d.mite; // stalagmites are blunter and wider (the drop splashes)
							}
							r_drips.push_back(d);
						}
					}
				}
				rock_above = rock;
			}
		}
	}
}

// Flowstone: the calcite the drips leave round each formation's foot and at its roof, a low mound under standing
// forms (sheets where mounds meet) and a boss round hanging ones, added to the rock with a smooth maximum so the
// forms rise out of the floor and roof rather than standing on them. r_weight: how close p is to flowstone (0..1).
real_t CaveNetwork3D::_flowstone(const LocalVector<Drip> &p_drips, const Vector3 &p_p, real_t p_rock, real_t *r_weight) {
	real_t f = p_rock;
	real_t w = 0.0;
	for (const Drip &d : p_drips) {
		const bool stands = d.kind == SPEL_COLUMN || d.mite > 0.0;
		if (stands) {
			const real_t rad = d.kind == SPEL_COLUMN ? d.rad : d.mrad;
			const real_t R = 2.6 * rad + 0.35, h = 0.12 + 0.6 * rad;
			const Vector3 q = p_p - d.foot;
			if (q.length_squared() < (R + 0.6) * (R + 0.6)) {
				const Vector3 e(q.x / R, q.y / h, q.z / R);
				const real_t sd = (e.length() - 1.0) * MIN(R, h);
				const real_t k = 0.25;
				const real_t hh = CLAMP(0.5 + 0.5 * (-sd - f) / k, 0.0, 1.0);
				f = Math::lerp(f, -sd, hh) + k * hh * (1.0 - hh); // smooth max(f, -sd)
				w = MAX(w, CLAMP(1.0 - (e.length() - 1.0) / 0.6, 0.0, 1.0));
			}
		}
		if (d.kind != SPEL_COLUMN) {
			const real_t rad = d.kind == SPEL_CURTAIN ? 0.25 : d.rad;
			const real_t R = 2.2 * rad + 0.25, h = 0.1 + 0.5 * rad;
			const Vector3 q = p_p - d.roof;
			if (q.length_squared() < (R + 0.5) * (R + 0.5)) {
				const Vector3 e(q.x / R, q.y / h, q.z / R);
				const real_t sd = (e.length() - 1.0) * MIN(R, h);
				const real_t k = 0.2;
				const real_t hh = CLAMP(0.5 + 0.5 * (-sd - f) / k, 0.0, 1.0);
				f = Math::lerp(f, -sd, hh) + k * hh * (1.0 - hh);
				w = MAX(w, CLAMP(1.0 - (e.length() - 1.0) / 0.5, 0.0, 1.0));
			}
		} else {
			// A column's roof end flares into the roof too.
			const real_t R = 2.0 * d.rad + 0.3, h = 0.1 + 0.5 * d.rad;
			const Vector3 q = p_p - d.roof;
			if (q.length_squared() < (R + 0.5) * (R + 0.5)) {
				const Vector3 e(q.x / R, q.y / h, q.z / R);
				const real_t sd = (e.length() - 1.0) * MIN(R, h);
				const real_t k = 0.2;
				const real_t hh = CLAMP(0.5 + 0.5 * (-sd - f) / k, 0.0, 1.0);
				f = Math::lerp(f, -sd, hh) + k * hh * (1.0 - hh);
				w = MAX(w, CLAMP(1.0 - (e.length() - 1.0) / 0.5, 0.0, 1.0));
			}
		}
	}
	if (r_weight) {
		*r_weight = w;
	}
	return f;
}

// Rimstone (gours; docs/ideas/rocks.md, "Cave rimstone pools"): water spreading thinly over a floor below the drips
// loses CO2 fastest where it speeds up over a rise, so calcite grows there into a dam that holds a pool behind it
// (Hammer, Dysthe, Jamtveit et al. 2007, 2010). Below a standing formation on a floor falling 2 to 20 degrees, a
// cascade of pools steps down the fall line. Each dam is a crescent across the slope, bowed downstream, sinuous, with
// a level crest at the pool's spill level and a rounded section whose downstream face drops to the floor below; its
// ends run into the floor where it rises above the level. Each pool's outline is where the floor stays under the level
// inside the dam. Steeper floors give lower, closer dams (microgours), gentle ones wide shallow pools. The chunk that
// owns the drip's foot builds the whole cascade, so it is built once.
void CaveNetwork3D::_rimstone(const LocalVector<Drip> &p_drips, const Vector3 &p_own_from, real_t p_own_size, Chunk &r_chunk) const {
	const TerrainGenerator3D *gen = mesh_gen;
	if (rimstone <= 0.0 || !gen) {
		return;
	}
	const uint32_t ns = uint32_t(seed) * 2654435761u + 71u;
	const Vector3 own_to = p_own_from + Vector3(p_own_size, p_own_size, p_own_size);
	PackedVector3Array mv, mn;
	PackedVector2Array muv;
	PackedInt32Array mi;
	for (const Drip &d : p_drips) {
		const bool stands = d.kind == SPEL_COLUMN || d.mite > 0.0;
		const Vector3 ft = d.foot;
		if (!stands || ft.x < p_own_from.x || ft.y < p_own_from.y || ft.z < p_own_from.z || ft.x >= own_to.x || ft.y >= own_to.y || ft.z >= own_to.z) {
			continue;
		}
		const int hx = int(Math::floor(ft.x * 10.0)), hy = int(Math::floor(ft.y * 10.0)), hz = int(Math::floor(ft.z * 10.0));
		if (cave_hash(hx, hy, hz, ns) > MIN(0.6 * rimstone, 1.0)) {
			continue;
		}
		FieldSource src;
		_gather(AABB(ft - Vector3(9, 4, 9), Vector3(18, 8, 18)), src);
		auto F = [&](real_t x, real_t y, real_t z) {
			const Vector3 q(x, y, z);
			return _flowstone(p_drips, q, _rock(src, gen, q));
		};
		// The floor under (x, z) searched down from y_from, which must be in the air.
		auto floor_at = [&](const Vector2 &p, real_t y_from, real_t &r_y) -> bool {
			if (F(p.x, y_from, p.y) > 0.0) {
				return false;
			}
			real_t prev = y_from;
			for (real_t y = y_from - 0.04; y > y_from - 1.5; y -= 0.04) {
				if (F(p.x, y, p.y) > 0.0) {
					real_t lo = y, hi = prev;
					for (int k = 0; k < 6; k++) {
						const real_t m = 0.5 * (lo + hi);
						(F(p.x, m, p.y) > 0.0 ? lo : hi) = m;
					}
					r_y = 0.5 * (lo + hi);
					return true;
				}
				prev = y;
			}
			return false;
		};
		// The floor's fall line round the formation's foot, outside its flowstone mound: a plane fitted to a ring.
		const real_t mrad = d.kind == SPEL_COLUMN ? d.rad : d.mrad;
		const real_t ring = 2.6 * mrad + 0.35 + 0.3;
		const Vector2 f2(ft.x, ft.z);
		real_t sa = 0.0, sb = 0.0, sxx = 0.0, szz = 0.0, mean = 0.0;
		int got = 0;
		real_t hk[12];
		bool okk[12];
		for (int k = 0; k < 12; k++) {
			const Vector2 o = Vector2(1, 0).rotated(Math::TAU * k / 12.0) * ring;
			okk[k] = floor_at(f2 + o, ft.y + 0.6, hk[k]);
			if (okk[k]) {
				mean += hk[k];
				got++;
			}
		}
		if (got < 9) {
			continue;
		}
		mean /= got;
		for (int k = 0; k < 12; k++) {
			if (okk[k]) {
				const Vector2 o = Vector2(1, 0).rotated(Math::TAU * k / 12.0) * ring;
				sa += (hk[k] - mean) * o.x;
				sb += (hk[k] - mean) * o.y;
				sxx += o.x * o.x;
				szz += o.y * o.y;
			}
		}
		const Vector2 grad(sa / sxx, sb / szz);
		const real_t slope0 = grad.length();
		if (slope0 < 0.035 || slope0 > 0.364) {
			continue; // flatter than 2 degrees: one sheet of flowstone; steeper than 20: it runs off as a coat
		}
		Vector2 dir = -grad / slope0;
		Vector2 p2 = f2 + dir * ring;
		real_t py;
		if (!floor_at(p2, ft.y + 0.6, py)) {
			continue;
		}
		const int n_pools = 2 + int(cave_hash(hx, hy, hz, ns + 1u) * 5.0f);
		for (int i = 0; i < n_pools; i++) {
			const float r1 = cave_hash(hx + i, hy, hz, ns + 11u), r2 = cave_hash(hx + i, hy, hz, ns + 12u), r3 = cave_hash(hx + i, hy, hz, ns + 13u);
			// Steer down the local fall line, then measure the slope along it.
			Vector2 perp(-dir.y, dir.x);
			real_t yl, yr, ya;
			if (floor_at(p2 + dir * 0.3 + perp * 0.3, py + 0.5, yl) && floor_at(p2 + dir * 0.3 - perp * 0.3, py + 0.5, yr)) {
				dir = (dir - perp * CLAMP((yl - yr) / 0.6, -0.5, 0.5)).normalized();
				perp = Vector2(-dir.y, dir.x);
			}
			if (!floor_at(p2 + dir * 0.5, py + 0.5, ya)) {
				break;
			}
			const real_t s = (py - ya) / 0.5;
			if (s < 0.02 || s > 0.45) {
				break;
			}
			const real_t h = Math::lerp(0.09, 0.03, CLAMP(s / 0.36, 0.0, 1.0)) * (0.7 + 0.6 * r1);
			const real_t L = CLAMP(h / s, 0.15, 1.4);
			const real_t W = CLAMP(L * (1.6 + 1.2 * r2), 0.5, 2.6);
			const Vector2 c2 = p2 + dir * L;
			real_t yc;
			if (!floor_at(c2, py + 0.3, yc)) {
				break;
			}
			real_t level = yc + h;
			// The crest: a crescent bowed downstream (its middle furthest down), sinuous, run out to each side until
			// it meets floor rising above the level or a wall (on a level-bottomed passage that is wall to wall).
			const real_t bow = 0.22 * W * (0.5 + r3);
			const real_t du = 0.035;
			auto crest_at = [&](real_t u) {
				const Vector2 pos0 = c2 + perp * u;
				const real_t t = u / (0.5 * W);
				const real_t wig = (cave_fbm(Vector3(pos0.x * 5.0, yc * 3.0, pos0.y * 5.0), ns + 20u, 3) - 0.5f) * 0.16 * MIN(W, real_t(1.0));
				return pos0 - dir * (bow * MIN(t * t, real_t(4.0))) + dir * wig;
			};
			LocalVector<Vector2> side_q[2];
			LocalVector<real_t> side_f[2];
			bool closed[2] = { false, false };
			for (int sd = 0; sd < 2; sd++) {
				for (real_t u = du; u < 4.0; u += du) {
					const Vector2 qq = crest_at(sd == 0 ? -u : u);
					real_t ff;
					if (!floor_at(qq, level + 0.4, ff)) {
						ff = level + 1.0; // a wall
					}
					side_q[sd].push_back(qq);
					side_f[sd].push_back(ff);
					if (ff >= level) {
						closed[sd] = true;
						break;
					}
				}
			}
			if (!closed[0] || !closed[1]) {
				break; // it would spill round an open end
			}
			LocalVector<Vector2> q;
			LocalVector<real_t> fy;
			for (int k = int(side_q[0].size()) - 1; k >= 0; k--) {
				q.push_back(side_q[0][k]);
				fy.push_back(side_f[0][k]);
			}
			q.push_back(crest_at(0.0));
			fy.push_back(yc);
			for (uint32_t k = 0; k < side_q[1].size(); k++) {
				q.push_back(side_q[1][k]);
				fy.push_back(side_f[1][k]);
			}
			const int M = int(q.size());
			if (level - yc < 0.012 || M > 260) {
				break;
			}
			// A dam over a hollow in the floor would stand as a wall: rims stay low (tens of centimetres at most).
			real_t tallest = 0.0;
			for (int j = 1; j < M - 1; j++) {
				tallest = MAX(tallest, level - fy[j]);
			}
			if (tallest > 0.25) {
				break;
			}
			const int jl = 1, jr = M - 2;
			const int j0 = jl - 1, j1 = jr + 1;
			// The pool: rays from inside it to where the floor rises to the level (rock at the water line) or the
			// dam's crest; a ray that runs on means the water would leak, so no pool.
			const Vector2 pc = c2 - dir * (L * 0.5 + bow * 0.3);
			real_t ypc;
			if (!floor_at(pc, level + 0.3, ypc) || ypc >= level - 0.004) {
				break;
			}
			const int RAYS = 32;
			PackedVector2Array outline;
			outline.resize(RAYS);
			int leaks = 0;
			const real_t reach = MAX(real_t(1.5) * MAX(L, W), real_t(0.6) * q[0].distance_to(q[q.size() - 1]) + real_t(0.5));
			for (int k = 0; k < RAYS; k++) {
				const Vector2 rd = Vector2(1, 0).rotated(Math::TAU * k / RAYS);
				real_t r = 0.0;
				bool hit = false;
				for (r = 0.03; r < reach; r += 0.03) {
					const Vector2 a = pc + rd * (r - 0.03), b = pc + rd * r;
					if (F(b.x, level, b.y) > 0.0) {
						hit = true;
					}
					for (int j = j0; j < j1 && !hit; j++) {
						Vector2 x;
						if (Geometry2D::segment_intersects_segment(a, b, q[j], q[j + 1], &x)) {
							hit = true;
						}
					}
					if (hit) {
						break;
					}
				}
				leaks += hit ? 0 : 1;
				outline.write[k] = rd * MIN(r, reach);
			}
			if (leaks > 2) {
				break;
			}
			// A ray that ran on (up to two may) would leave a long spike in the outline, a sliver of water reaching
			// far past the pool under the floor: it takes the shorter of its neighbours' reaches instead.
			{
				LocalVector<uint8_t> ran;
				ran.resize(RAYS);
				for (int k = 0; k < RAYS; k++) {
					ran[k] = outline[k].length() >= reach - 0.031 ? 1 : 0;
				}
				for (int k = 0; k < RAYS; k++) {
					if (!ran[k]) {
						continue;
					}
					real_t best = reach;
					for (int st = 1; st < RAYS / 2; st++) {
						const int a = (k + st) % RAYS, b = (k - st + RAYS) % RAYS;
						if (!ran[a]) {
							best = MIN(best, outline[a].length());
						}
						if (!ran[b]) {
							best = MIN(best, outline[b].length());
						}
						if (best < reach) {
							break;
						}
					}
					outline.write[k] = outline[k].normalized() * best;
				}
			}
			RimPool pool;
			pool.center = Vector3(pc.x, level, pc.y);
			pool.depth = MAX(level - ypc, real_t(0.01));
			pool.outline = outline;
			r_chunk.pools.push_back(pool);
			// The dam: a swept section along the crest, from its upstream foot (under the water) over a rounded top
			// at the level to its downstream foot on the floor below, its downstream face flaring with the drop.
			const int K = 11;
			const int base = mv.size();
			real_t arc = 0.0;
			for (int j = j0; j <= j1; j++) {
				const Vector2 Q = q[j];
				const Vector2 T = (q[MIN(j + 1, M - 1)] - q[MAX(j - 1, 0)]).normalized();
				Vector2 n(T.y, -T.x);
				if (n.dot(Q - pc) < 0.0) {
					n = -n;
				}
				const bool end = j == j0 || j == j1;
				const real_t fj = MIN(fy[j], level + 0.05);
				const real_t hj = end ? 0.0 : MAX(level - fj, real_t(0.0));
				real_t fd;
				if (!floor_at(Q + n * 0.1, level + 0.3, fd)) {
					fd = fj - 0.02;
				}
				fd = MIN(fd, fj);
				if (j > j0) {
					arc += Q.distance_to(q[j - 1]);
				}
				// Crenellations: the crest a few millimetres up and down; the width wanders.
				const real_t cren = 0.003 * (cave_noise(Vector3(arc * 45.0, 0.0, real_t(i) * 7.0), ns + 30u) - 0.5f) * 2.0;
				const real_t w = (0.025 + 0.3 * MIN(hj, real_t(0.12))) * (0.6 + 0.8 * cave_noise(Vector3(arc * 9.0, 3.0, real_t(i)), ns + 31u));
				// The downstream face grows in lobes (the spill is faster over some lips than others).
				const real_t lobe = 0.6 + 0.8 * cave_noise(Vector3(arc * 28.0, 5.0, real_t(i) * 3.0), ns + 32u);
				const real_t top = end ? fj - 0.012 : level + 0.004 + cren;
				for (int k = 0; k < K; k++) {
					const real_t th = Math::PI * (1.0 - real_t(k) / real_t(K - 1));
					const real_t cs = Math::cos(th), sn = Math::sin(th);
					const real_t bottom = (cs < 0.0 ? fj : fd) - 0.03;
					real_t y, off;
					if (cs < 0.0) {
						// Upstream: a steep face down into the pool under a small rounded lip.
						y = bottom + (top - bottom) * Math::pow(MAX(sn, real_t(0.0)), real_t(0.3));
						off = cs * 0.5 * w;
					} else {
						// Downstream: the dam grows out of the floor. Its face is a concave apron of flowstone flaring
						// out over the floor below (one and a half times the drop), meeting it at a low angle, so the rim
						// reads as the floor rising into a crest rather than a tube laid on it.
						const real_t up = 1.0 - cs; // 0 at the foot, 1 at the crest
						const real_t drop = MAX(top - fd, real_t(0.0));
						y = bottom + (top - bottom) * (0.25 * up + 0.75 * up * up * up);
						off = (0.5 * w * sn + (0.4 * w + 1.5 * drop) * lobe * (1.0 - up)) * (cs > 0.0 ? 1.0 : 0.0);
						if (k == K - 1) {
							y = fd - 0.03 - 0.45 * MAX(off - 0.1, real_t(0.0)); // the apron's edge under the floor's surface (it falls on past fd)
						}
					}
					const Vector2 P = Q + n * off;
					mv.push_back(Vector3(P.x, y, P.y));
					mn.push_back(Vector3());
					muv.push_back(Vector2(arc, real_t(k) / real_t(K - 1)));
				}
			}
			const int rows = j1 - j0 + 1;
			for (int j = 0; j < rows - 1; j++) {
				for (int k = 0; k < K - 1; k++) {
					const int a = base + j * K + k, b = a + 1, c = a + K, e = c + 1;
					const int tri[2][3] = { { a, c, b }, { b, c, e } };
					for (int t = 0; t < 2; t++) {
						int v0 = tri[t][0], v1 = tri[t][1], v2 = tri[t][2];
						// Outward: away from the crest line and up; Godot's front faces wind clockwise (the cross
						// product points into the solid).
						const Vector3 cn = (mv[v1] - mv[v0]).cross(mv[v2] - mv[v0]);
						const Vector2 Qa = q[j0 + j];
						const Vector3 mid = (mv[v0] + mv[v1] + mv[v2]) / 3.0;
						const Vector3 out = Vector3(mid.x - Qa.x, 0.0, mid.z - Qa.y).normalized() * 0.5 + Vector3(0, 1, 0) * (mid.y > level - 0.01 ? 1.0 : 0.2);
						if (cn.dot(out) > 0.0) {
							SWAP(v1, v2);
						}
						const Vector3 fnrm = -(mv[v1] - mv[v0]).cross(mv[v2] - mv[v0]);
						mn.write[v0] += fnrm;
						mn.write[v1] += fnrm;
						mn.write[v2] += fnrm;
						mi.push_back(v0);
						mi.push_back(v1);
						mi.push_back(v2);
					}
				}
			}
			// On down: the next pool starts at this dam's foot.
			p2 = c2 + dir * 0.06;
			if (!floor_at(p2, level + 0.2, py)) {
				break;
			}
		}
	}
	// A pool's rays stop only at its own dam, so a lower pool's outline can run on upstream under the water of the
	// pool above it (whose floor is lower still), and two chains can find the same basin. One body of water has one
	// level: where a higher pool (or an earlier one at the same level) already holds the floor, the other's sheet
	// ends; a pool left with almost nothing is dropped.
	{
		const int np = int(r_chunk.pools.size());
		LocalVector<Rect2> boxes;
		boxes.resize(np);
		for (int a = 0; a < np; a++) {
			const RimPool &pa = r_chunk.pools[a];
			Rect2 b(Vector2(pa.center.x, pa.center.z), Vector2());
			for (const Vector2 &o : pa.outline) {
				b.expand_to(Vector2(pa.center.x, pa.center.z) + o);
			}
			boxes[a] = b;
		}
		LocalVector<bool> keep;
		keep.resize(np);
		for (int a = 0; a < np; a++) {
			RimPool &pa = r_chunk.pools[a];
			const Vector2 ca(pa.center.x, pa.center.z);
			LocalVector<int> over;
			for (int b = 0; b < np; b++) {
				const RimPool &pb = r_chunk.pools[b];
				const bool above = pb.center.y > pa.center.y + 0.002 || (b < a && Math::abs(pb.center.y - pa.center.y) <= 0.002);
				if (b != a && above && boxes[a].intersects(boxes[b])) {
					over.push_back(b);
				}
			}
			real_t sum = 0.0;
			for (int k = 0; k < pa.outline.size(); k++) {
				const Vector2 o = pa.outline[k];
				const real_t len = o.length();
				const Vector2 rd = len > 0.0 ? o / len : Vector2();
				real_t r = len;
				for (real_t t = 0.0; t < len && !over.is_empty(); t += 0.03) {
					const Vector2 x = ca + rd * t;
					bool inside = false;
					for (int b : over) {
						const RimPool &pb = r_chunk.pools[b];
						if (Geometry2D::is_point_in_polygon(x - Vector2(pb.center.x, pb.center.z), Vector<Vector2>(pb.outline))) {
							inside = true;
							break;
						}
					}
					if (inside) {
						r = MAX(t - 0.03, real_t(0.0));
						break;
					}
				}
				pa.outline.write[k] = rd * r;
				sum += r;
			}
			keep[a] = sum / MAX(pa.outline.size(), 1) > 0.06;
		}
		for (int a = np - 1; a >= 0; a--) {
			if (!keep[a]) {
				r_chunk.pools.remove_at(a);
			}
		}
	}
	if (mi.is_empty()) {
		return;
	}
	for (int k = 0; k < mn.size(); k++) {
		mn.write[k] = mn[k].length_squared() > 1e-14f ? mn[k].normalized() : Vector3(0, 1, 0);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = mv;
	arrays[Mesh::ARRAY_NORMAL] = mn;
	arrays[Mesh::ARRAY_TEX_UV] = muv;
	arrays[Mesh::ARRAY_INDEX] = mi;
	r_chunk.rim_mesh.instantiate();
	r_chunk.rim_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	r_chunk.triangles += mi.size() / 3;
}

struct CaveMeshJob {
	const CaveNetwork3D *net;
	LocalVector<Vector3i> keys;
	LocalVector<real_t> cells; // each key's grid (mesh_cell when empty)
	LocalVector<uint8_t> fades; // each refined key's faces toward coarse neighbours
	LocalVector<CaveNetwork3D::Chunk> made;
	LocalVector<CaveNetwork3D::Chunk *> out;
	HashSet<Vector3i> pinned;
};

void CaveNetwork3D::_mesh_job(void *p_data, uint32_t p_index) {
	CaveMeshJob *job = static_cast<CaveMeshJob *>(p_data);
	job->net->_mesh_chunk(job->keys[p_index], *job->out[p_index], p_index < job->cells.size() ? job->cells[p_index] : job->net->mesh_cell, p_index < job->fades.size() ? job->fades[p_index] : 0);
}

// The faces of a chunk whose neighbour across them is (or is about to be) on the coarse grid.
template <typename F>
uint8_t CaveNetwork3D::_fade_faces(const Vector3i &p_key, F p_cell_of) const {
	uint8_t m = 0;
	for (int ax = 0; ax < 3; ax++) {
		for (int sd = 0; sd < 2; sd++) {
			Vector3i nk = p_key;
			nk[ax] += sd ? 1 : -1;
			if (p_cell_of(nk) >= mesh_cell - 1e-4) {
				m |= uint8_t(1 << (2 * ax + sd));
			}
		}
	}
	return m;
}

void CaveNetwork3D::_apply_wall_scan() {
	if (default_wall.is_null()) {
		return;
	}
	default_wall->set_shader_parameter("cave_scan", wall_scan.is_valid());
	if (wall_scan.is_valid()) {
		default_wall->set_shader_parameter("cave_scan_albedo", wall_scan.albedo);
		default_wall->set_shader_parameter("cave_scan_mean", wall_scan.mean);
		default_wall->set_shader_parameter("cave_scan_scale", 1.0f / wall_scan.tile);
		default_wall->set_shader_parameter("cave_scan_normal", wall_scan.normal);
		default_wall->set_shader_parameter("cave_scan_normal_strength", wall_scan.normal.is_valid() ? wall_scan.normal_strength : 0.0f);
	}
}

// Scanned detail on the default walls: the art folder's scans.cfg section [cave] (system="rocks"). Returns 1 when
// loaded.
int CaveNetwork3D::load_scan_set(const String &p_dir) {
	if (!rock_scan_load(p_dir, "cave", wall_scan)) {
		WARN_PRINT(vformat("CaveNetwork3D: no [cave] scan in '%s' (fetch the art first): the walls keep their procedural surface only.", p_dir.path_join("scans.cfg")));
		_apply_wall_scan();
		return 0;
	}
	_apply_wall_scan();
	return 1;
}

Ref<Material> CaveNetwork3D::_wall_material() {
	if (wall_material.is_valid()) {
		return wall_material;
	}
	if (default_wall.is_valid()) {
		return default_wall;
	}
	// Limestone walls in world space (no UVs on a surface-nets mesh): pale grey mottled at metres, darker and wet
	// toward the floor, the sediment floor brown and smoother; no light of its own.
	Ref<Shader> sh;
	sh.instantiate();
	sh->set_code(R"(shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;
)" + BaseMaterial3D::get_camera_cutout_shader_code() + R"(
uniform vec3 rock_color = vec3(0.30, 0.29, 0.26);
uniform vec3 sediment_color = vec3(0.13, 0.10, 0.07);
uniform vec3 sand_color = vec3(0.4, 0.3, 0.17);
uniform float sea_level = -1e9;
uniform int debug_view = 0; // CAVE_WALL_DEBUG: 1 streak/wet/floor, 2 shells/crack/foot, 3 chunks, 4 COLOR, 5 normal, 6 bumped
uniform float scallops_amount = 1.0;
// Scanned detail on the walls (CaveNetwork3D.load_scan_set, docs/ideas/scan-textures.md): triplanar in world space at
// the scan's real size, its colour over its mean (the walls keep their own colour) and its normal on the relief's.
uniform bool cave_scan = false;
uniform sampler2D cave_scan_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D cave_scan_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec3 cave_scan_mean = vec3(1.0);
uniform float cave_scan_scale = 0.37;
uniform float cave_scan_normal_strength = 0.0;
varying vec3 w_pos;
varying vec3 w_nrm;
float h3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float vn(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(h3(i), h3(i + vec3(1, 0, 0)), f.x), mix(h3(i + vec3(0, 1, 0)), h3(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(h3(i + vec3(0, 0, 1)), h3(i + vec3(1, 0, 1)), f.x), mix(h3(i + vec3(0, 1, 1)), h3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p) { return 0.5 * vn(p) + 0.25 * vn(p * 2.03 + 7.0) + 0.125 * vn(p * 4.1 + 3.0) + 0.0625 * vn(p * 8.3 + 1.0); }
void vertex() {
	w_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	w_nrm = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}
// Joints: two vertical sets (planes 1.7 and 2.3 m apart, crossing at about 70 degrees) and the bedding planes,
// opened by solution into grooves: a V a few centimetres wide (wider where noise opens it), broken into lengths.
// Returned as groove depth 0..1; the shading comes from the bump (the groove's sides catch and lose the light), not
// from painting a line.
float groove(float a, float w) { return smoothstep(1.0 - w, 1.0, a); }
float joints_w(vec3 p, vec3 p_n, float p_wide) {
	// Real joints wander and die out: the planes are warped by up to a third of their spacing, and each set opens
	// only along a minority of its length (dissolution follows the few that carried water).
	// A crack is never a ruled line: it kinks at the centimetre (the grains it breaks round) as well as the metre, and
	// its width runs from a hairline to a few centimetres where solution opened it.
	float wob = 0.6 * (fbm(p * 0.35 + 2.0) - 0.5) + 0.12 * (fbm(p * 1.9) - 0.5) + 0.03 * (vn(p * 9.0 + 5.0) - 0.5);
	float wv = (0.008 + 0.06 * smoothstep(0.35, 0.85, fbm(p * 1.3 + 41.0))) * p_wide;
	float a = abs(fract(dot(p.xz, vec2(0.94, 0.34)) / 1.7 + wob) - 0.5) * 2.0;
	float b = abs(fract(dot(p.xz, vec2(-0.17, 0.98)) / 2.3 + wob * 1.3) - 0.5) * 2.0;
	float c = abs(fract(p.y / 1.1 + 0.5 * wob + 0.4 * fbm(p * 0.2)) - 0.5) * 2.0;
	float ma = smoothstep(0.45, 0.55, fbm(p * 0.35 + 3.0)), mb = smoothstep(0.48, 0.58, fbm(p * 0.3 + 9.0)), mc = smoothstep(0.45, 0.55, fbm(p * 0.25 + 15.0));
	// Each length dies out and starts again (en echelon), a few decimetres to metres long.
	float brk = smoothstep(0.3, 0.42, vn(p * 1.6 + 23.0));
	// A plane's trace on the wall is a line only where the wall cuts across it; where the wall runs nearly along the
	// plane the trace smears into blots metres wide, so each set fades out there (the joint is then the wall itself).
	float fa = 1.0 - smoothstep(0.7, 0.9, abs(dot(p_n, vec3(0.94, 0.0, 0.34))));
	float fb = 1.0 - smoothstep(0.7, 0.9, abs(dot(p_n, vec3(-0.17, 0.0, 0.98))));
	float fc = 1.0 - smoothstep(0.7, 0.9, abs(p_n.y));
	return brk * max(max(fa * ma * groove(a, wv), fb * mb * groove(b, wv * 0.8)), fc * mc * groove(c, wv * 1.5));
}
float joints(vec3 p, vec3 p_n) { return joints_w(p, p_n, 1.0); }
// Worley distances (nearest, second) and the nearest cell's id, for scallops and the stream's clasts.
vec3 wor(vec3 p, out vec3 r_id) {
	vec3 i = floor(p), f = fract(p);
	float f1 = 8.0, f2 = 8.0;
	r_id = i;
	for (int z = -1; z <= 1; z++) {
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				vec3 o = vec3(float(x), float(y), float(z));
				vec3 r = o + vec3(h3(i + o), h3(i + o + 17.0), h3(i + o + 31.0)) - f;
				float d = dot(r, r);
				if (d < f1) {
					f2 = f1;
					f1 = d;
					r_id = i + o;
				} else if (d < f2) {
					f2 = d;
				}
			}
		}
	}
	return vec3(sqrt(f1), sqrt(f2), 0.0);
}
// Microgours: rimstone at the thin sheet's scale, a scale-like net of small cells 3 to 8 cm across with a crenulate
// rim round each (Hill and Forti 1997, "Cave Minerals of the World"). Worley cells in plan, their borders the rims (F2 -
// F1 small), the plan warped so the rims wander; a sharp crest falling off to each side.
float mgour(vec3 p) {
	vec3 q = vec3(p.x, 0.0, p.z) * 18.0;
	q.xz += 1.2 * vec2(fbm(p * 1.3 + 41.0), fbm(p * 1.3 + 77.0));
	vec3 id;
	vec3 w = wor(q, id);
	float edge = w.y - w.x;
	return 0.003 * (1.0 - smoothstep(0.0, 0.3, edge)) * (0.6 + 0.4 * h3(id));
}
// Scallops (Curl 1966, 1974; Blumberg and Curl 1974): dish hollows dissolved by the flow, a few centimetres to a
// couple of decimetres long (shorter where the water ran faster), longer along the flow than up the wall, sharp-rimmed
// where two meet. The walls' flow ran along the passage, so near enough horizontal: cells 15 cm along, 9 cm up.
float scallop(vec3 p) {
	vec3 id;
	vec3 w = wor(p * vec3(6.5, 11.0, 6.5), id);
	return smoothstep(0.0, 1.0, w.x / max(0.5 * (w.x + w.y), 1e-3)); // 0 in the dish, 1 on the rims
}
// The stream's clasts: rounded cobbles and pebbles, coarsest mid-channel and finer to the margins (the flow sorts them,
// Bridge 2003); each a dome over the sand between them. p_size the clast size in metres.
float clasts(vec3 p, float p_size, out vec3 r_id) {
	vec3 w = wor(p / p_size, r_id);
	// Not every cell holds a clast (sand shows between them), and each is its own size.
	float r2 = mix(0.2, 0.5, h3(r_id + 3.0));
	float dome = sqrt(clamp(1.0 - w.x * w.x / r2, 0.0, 1.0));
	return dome * step(0.22, h3(r_id + 11.0)) * smoothstep(0.0, 0.12, w.y - w.x);
}
// Spalls on the bank at a wall's foot: angular flakes fallen from the wall, flat-topped polygons (Worley cells with
// sharp edges, not domes), some missing so the fill shows between.
float chips(vec3 p, float p_size, out vec3 r_id) {
	vec3 w = wor(p / p_size, r_id);
	// Each flake its own size inside its cell; most cells hold only fill.
	float keep = step(0.55, h3(r_id + 11.0));
	float r = mix(0.25, 0.45, h3(r_id + 6.0));
	return keep * smoothstep(0.0, 0.08, w.y - w.x) * (1.0 - smoothstep(r - 0.05, r, w.x)) * (0.6 + 0.4 * h3(r_id + 4.0));
}
float relief(vec3 p, vec3 p_n, float p_joint, float p_near, float p_wall, float p_bed) {
	float h = 0.6 * fbm(p * 3.3) + 0.25 * fbm(p * 12.0 + 5.0) + 0.08 * vn(p * 48.0);
	h += p_near * (0.2 * vn(p * 26.0 + 2.0) + 0.04 * vn(p * 90.0 + 9.0) + 0.03 * vn(p * 240.0 + 4.0));
	if (p_near > 0.01) {
		// Close up, solution pits and vugs a few millimetres across, sharp-edged, in the micrite.
		vec3 pid;
		vec3 pw = wor(p * 30.0, pid);
		float pr = mix(0.08, 0.22, h3(pid + 5.0));
		h -= p_near * 0.12 * step(0.8, h3(pid + 2.0)) * (1.0 - smoothstep(pr - 0.06, pr, pw.x));
	}
	float bed = fract(p.y / 1.1 + 0.4 * fbm(p * 0.6));
	h += 0.3 * smoothstep(0.0, 0.08, bed) * (1.0 - bed);
	h -= 0.3 * p_joint * joints(p, p_n);
	if (p_wall > 0.01) {
		h += 0.45 * p_wall * scallop(p);
	}
	if (p_bed > 0.01) {
		vec3 id;
		h = mix(h, 0.8 * clasts(p, mix(0.008, 0.02, p_bed * p_bed), id), smoothstep(0.1, 0.45, p_bed));
	}
	return h;
}
void fragment() {
	// The camera cut-out (world-links, 904b8caf): the hole through whatever stands between the camera and the player.
	if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
	float m = fbm(w_pos * 0.45);
	float fine = fbm(w_pos * 3.1);
	// Limestone grain: a micritic matrix speckled with paler shell fragments and darker grains (2 cm to 1 mm).
	float grain = vn(w_pos * 55.0) * 0.6 + vn(w_pos * 160.0) * 0.4;
	// Shell fragments a few millimetres long: at 4 cm they read as pale flakes painted on the wall, so they are kept
	// small and faint, and fade to their mean tone once a pixel covers several.
	float shell_px = 1.0 - smoothstep(0.004, 0.012, length(VERTEX) * 0.0009);
	float shells = smoothstep(0.8, 0.88, vn(w_pos * 90.0 + 7.0)) * shell_px;
	vec3 col = rock_color * (0.7 + 0.6 * m) * (0.85 + 0.3 * fine) * (0.82 + 0.36 * grain);
	col = mix(col, col * 1.2 + 0.02, shells * 0.5 + 0.03 * (1.0 - shell_px));
	// Beds: darker bands every half metre or so.
	col *= 0.85 + 0.15 * smoothstep(0.3, 0.7, sin(w_pos.y * 11.0 + 3.0 * m) * 0.5 + 0.5);
	// Limestone is rarely one grey: beds differ in purity (paler, creamier micrite against darker, muddier beds), iron
	// stains seep orange-brown from joints and bedding, and dark manganese films coat the lower walls where floods sat.
	float purity = fbm(vec3(w_pos.x * 0.12, w_pos.y * 0.9, w_pos.z * 0.12) + 61.0);
	col *= mix(vec3(0.82, 0.8, 0.78), vec3(1.18, 1.12, 1.0), smoothstep(0.3, 0.7, purity));
	float iron = smoothstep(0.6, 0.78, fbm(vec3(w_pos.x * 1.1, w_pos.y * 0.6, w_pos.z * 1.1) + 77.0));
	col = mix(col, col * vec3(1.25, 0.95, 0.65), 0.55 * iron);
	// Sediment rests on floors under about 30 degrees; steeper ramps (a passage climbing to the next level) are rock
	// with a thin washed silt drape, not a pale sand slope (which read as a decal stuck on the far wall).
	float floor_w = smoothstep(0.55, 0.85, w_nrm.y);
	float fill_w = smoothstep(0.8, 0.93, w_nrm.y);
	// Joints stop at the floor: its sediment fills over them.
	float joint_w = 1.0 - smoothstep(0.3, 0.6, w_nrm.y);
	float crack = joints(w_pos, w_nrm) * joint_w;
	// The crack's mouth is a shadowed slot with silt and dark manganese in it: dark, recessed, never a bright line.
	col *= mix(1.0, 0.4, crack);
	// Water seeping out of the crack stains a hand's width round it darker (the slot reads as a recess, not a line).
	col *= 1.0 - 0.3 * joints_w(w_pos, w_nrm, 4.0) * joint_w;
	// The floor's fill: brown cave earth, or beach sand where the sea carries it in (a few metres over the sea, the
	// same sand as the beach outside, so a sea cave's floor runs on from the shore with no seam).
	float sandy = (1.0 - smoothstep(3.5, 5.0, w_pos.y - sea_level)) * smoothstep(0.82, 0.95, w_nrm.y);
	vec3 fill = mix(sediment_color, sand_color, sandy) * (0.8 + 0.4 * fine) * (0.85 + 0.3 * grain);
	// Up on the walls a ledge holds only a thin drape of flood silt, darker and patchy (the pale fill drawn there read
	// as a decal); the full fill lies within the wall foot's reach of the floor (COLOR.b).
	float on_floor = smoothstep(0.0, 0.6, COLOR.b);
	float drape = floor_w * (1.0 - on_floor) * smoothstep(0.35, 0.65, fbm(w_pos * 2.1 + 51.0));
	col = mix(col, fill, fill_w * on_floor);
	// Close up the fill is grit, not a tint: sand grains and granules of a few millimetres, each its own tone (pale
	// calcite, grey limestone, a few dark chert), shaded as bumps below (the relief's clasts), so a near bank reads
	// as sediment rather than a haze.
	// Flowstone (the mesher's red: round formations, the rimstone pools and the sheet they stand in) is a smooth calcite
	// coat over the fill, so no grit and no pits show through it.
	float flow_c = smoothstep(0.15, 0.6, clamp(COLOR.r, 0.0, 1.0));
	float grit_w = fill_w * on_floor * (1.0 - smoothstep(1.5, 4.5, length(VERTEX))) * (1.0 - clamp(COLOR.g, 0.0, 1.0)) * (1.0 - flow_c);
	if (grit_w > 0.01) {
		vec3 gid;
		float gr = clasts(w_pos, 0.006, gid);
		float gk = h3(gid + 9.0);
		vec3 grain_col = fill * mix(0.6, 1.4, h3(gid)) * (gk > 0.93 ? 0.35 : 1.0);
		col = mix(col, grain_col, smoothstep(0.05, 0.3, gr) * grit_w * 0.85);
		col *= 1.0 - 0.25 * grit_w * (1.0 - smoothstep(0.0, 0.15, gr)); // the shadowed gaps between grains
	}
	drape = max(drape, (floor_w - fill_w) * on_floor * smoothstep(0.35, 0.65, fbm(w_pos * 2.1 + 51.0)));
	col = mix(col, col * 0.75 + sediment_color * 0.12, 0.6 * drape);
	// The bank where the fill meets the wall (the field's smooth fillet, normals between steep and level): spalls
	// fallen from the wall, paler and sharper than the fill, so the floor runs up into the rock through debris.
	float bank = smoothstep(0.15, 0.4, w_nrm.y) * (1.0 - smoothstep(0.8, 0.93, w_nrm.y)) * clamp(COLOR.b, 0.0, 1.0);
	if (bank > 0.0) {
		vec3 bid;
		float ch = chips(w_pos, 0.03, bid);
		// Near the fill's own tone (pale discs read as droplets): the spalls are the geometry's, this only grits it.
		vec3 chip_col = mix(fill, rock_color, 0.5) * mix(0.8, 1.15, h3(bid)) * (0.85 + 0.3 * grain);
		col = mix(col, mix(fill * 0.95, chip_col, smoothstep(0.05, 0.3, ch)), bank * 0.6);
	}
	// Close up, the micrite's own crisp speckle (a few millimetres), so a near wall never reads as smeared.
	float near_c = 1.0 - smoothstep(2.5, 6.0, length(VERTEX));
	col *= mix(1.0, (0.8 + 0.4 * vn(w_pos * 420.0 + 3.0)) * (0.75 + 0.5 * vn(w_pos * 130.0 + 8.0)) * (0.8 + 0.4 * vn(w_pos * 38.0 + 2.0)), near_c * (1.0 - floor_w));
	// Its pits dark (the relief's own, at 70 per metre).
	if (near_c > 0.01) {
		vec3 pid;
		vec3 pw = wor(w_pos * 30.0, pid);
		float pr = mix(0.08, 0.22, h3(pid + 5.0));
		col *= 1.0 - near_c * (1.0 - floor_w) * 0.45 * step(0.8, h3(pid + 2.0)) * (1.0 - smoothstep(pr - 0.06, pr, pw.x));
	}
	// The scan on the rock (not the fill, flowstone or the bed: their own surfaces are drawn above and below).
	vec3 scan_dn = vec3(0.0);
	float scan_w = cave_scan ? (1.0 - floor_w) * (1.0 - clamp(COLOR.r, 0.0, 1.0)) : 0.0;
	if (scan_w > 0.0) {
		vec3 tw = pow(abs(w_nrm), vec3(4.0));
		tw /= max(tw.x + tw.y + tw.z, 1e-4);
		vec3 sg = sign(w_nrm) + vec3(equal(sign(w_nrm), vec3(0.0)));
		vec2 ux = w_pos.zy * cave_scan_scale * vec2(sg.x, 1.0);
		vec2 uy = w_pos.xz * cave_scan_scale * vec2(sg.y, 1.0);
		vec2 uz = w_pos.xy * cave_scan_scale * vec2(-sg.z, 1.0);
		vec3 scan = (texture(cave_scan_albedo, ux).rgb * tw.x + texture(cave_scan_albedo, uy).rgb * tw.y + texture(cave_scan_albedo, uz).rgb * tw.z) / cave_scan_mean;
		col *= mix(vec3(1.0), scan, scan_w);
		vec2 nx = (texture(cave_scan_normal, ux).xy * 2.0 - 1.0) * cave_scan_normal_strength;
		vec2 ny = (texture(cave_scan_normal, uy).xy * 2.0 - 1.0) * cave_scan_normal_strength;
		vec2 nz = (texture(cave_scan_normal, uz).xy * 2.0 - 1.0) * cave_scan_normal_strength;
		scan_dn = scan_w * (vec3(0.0, nx.y, nx.x * sg.x) * tw.x + vec3(ny.x * sg.y, 0.0, ny.y) * tw.y + vec3(-nz.x * sg.z, nz.y, 0.0) * tw.z);
	}
	// Flowstone streaks: water runs down the walls in sheets, leaving smooth, paler calcite in vertical streaks
	// (noise stretched along the fall line).
	float wall = 1.0 - abs(w_nrm.y);
	float streak = smoothstep(0.68, 0.82, fbm(vec3(w_pos.x * 1.7, w_pos.y * 0.3, w_pos.z * 1.7) + 23.0)) * wall;
	col = mix(col, vec3(0.48, 0.42, 0.34) * (0.85 + 0.3 * fine), streak * 0.4);
	// Flowstone mounds and bosses round the formations (the mesher's red): smooth calcite.
	float flow = clamp(COLOR.r, 0.0, 1.0);
	col = mix(col, vec3(0.46, 0.38, 0.28) * (0.8 + 0.35 * fine), flow * 0.8);
	streak = max(streak, flow);
	// Wet only where water stands or runs: puddles in floor hollows, the streaks; the rest is damp, matte rock.
	float puddle = floor_w * on_floor * smoothstep(0.58, 0.68, fbm(w_pos * 0.7 + 31.0)); // not on high ledges
	// A stream's bed (the mesher's green): washed gravel and cobbles, the fines carried off, so darker and coarser
	// than the dry fill; wet over the bed and a margin a little wider than the water.
	float bed = clamp(COLOR.g, 0.0, 1.0);
	float bed_floor = bed * floor_w;
	if (bed_floor > 0.0) {
		// Each clast its own stone: limestone greys and creams, a few dark chert and brown sandstone pebbles, between
		// them coarse sand; a dark silt film on the clasts' lower sides.
		vec3 cid;
		// The granules and fine gravel between the stones (the stones themselves are geometry, _scatter_clasts).
		float size = mix(0.008, 0.02, bed * bed);
		float cl = clasts(w_pos, size, cid);
		float k = h3(cid + 5.0);
		vec3 stone = rock_color * mix(1.0, 2.1, h3(cid)) * mix(vec3(1.0), vec3(1.08, 1.0, 0.88), h3(cid + 2.0));
		stone = k > 0.96 ? vec3(0.16, 0.15, 0.14) : (k > 0.92 ? vec3(0.34, 0.25, 0.17) : stone);
		stone *= 0.85 + 0.3 * grain;
		vec3 sand = mix(sediment_color * 1.6, rock_color * 1.1, 0.4) * (0.75 + 0.5 * grain);
		vec3 gravel = mix(sand, stone, smoothstep(0.05, 0.3, cl));
		col = mix(col, gravel, smoothstep(0.1, 0.45, bed) * floor_w);
	}
	// The wall's foot by the water only damp (splash), so it never reads as water itself.
	float wet = clamp(max(puddle + 0.7 * streak, bed * mix(0.5, 1.0, floor_w)), 0.0, 1.0);
	ALBEDO = col * mix(1.0, 0.7, wet);
	ROUGHNESS = mix(0.82 + 0.12 * grain, 0.3, wet);
	// Under the water (the bed's core) the stones meet water, not air: their sheen all but goes (Fresnel at an
	// index ratio of 1.5 / 1.33), the shine is the water surface's. Only the wet margin glistens.
	float under = smoothstep(0.85, 1.0, bed) * floor_w;
	ROUGHNESS = mix(ROUGHNESS, 0.6, under);
	SPECULAR = mix(0.4, 0.08, under);
	// The relief as a bump on the world normal (its gradient off the surface), smoothed where flowstone coats it and
	// under puddles.
	float near = 1.0 - smoothstep(3.0, 8.0, length(VERTEX));
	// The gradient's step follows the finest relief drawn: a couple of millimetres close up (grit, the micrite's
	// grain), half a centimetre beyond.
	float e = mix(0.005, 0.0015, max(grit_w, 1.0 - smoothstep(0.8, 2.5, length(VERTEX))));
	float sc_w = wall * scallops_amount;
	float bed_b = max(bed_floor, 0.42 * grit_w); // the near fill's grit as bumps too
	float near_f = near * (1.0 - flow_c); // flowstone has no pits
	float h0 = relief(w_pos, w_nrm, joint_w, near_f, sc_w, bed_b);
	vec3 g = vec3(relief(w_pos + vec3(e, 0, 0), w_nrm, joint_w, near_f, sc_w, bed_b) - h0, relief(w_pos + vec3(0, e, 0), w_nrm, joint_w, near_f, sc_w, bed_b) - h0, relief(w_pos + vec3(0, 0, e), w_nrm, joint_w, near_f, sc_w, bed_b) - h0) / e;
	// Flowstone floors carry microgours: tiny sinuous rims a few centimetres apart, each a sharp crest with a gentle
	// back (the same growth as the big dams, at the thin sheet's scale), so the coat is not a blank smooth floor.
	float mg_w = flow_c * floor_w * (1.0 - smoothstep(2.0, 6.0, length(VERTEX)));
	vec3 mg_g = vec3(0.0);
	if (mg_w > 0.01) {
		float em = 0.004;
		float m0 = mgour(w_pos);
		mg_g = mg_w * vec3(mgour(w_pos + vec3(em, 0, 0)) - m0, 0.0, mgour(w_pos + vec3(0, 0, em)) - m0) / em;
	}
	vec3 n = normalize(w_nrm);
	g -= n * dot(g, n);
	// Sand and mud are smoother than the rock; flowstone and puddles smoother still.
	float amount = mix(mix(0.05, 0.1, near), 0.025, floor_w) * (1.0 - 0.7 * streak) * (1.0 - 0.8 * puddle);
	amount = mix(amount, 0.06, smoothstep(0.1, 0.45, bed_b)); // the clasts stand proud of the sand
	// The tilt is bounded (about 25 degrees): where several octaves' slopes add up, an unbounded bump turns the
	// normal past the light and leaves black blots, or a groove's lit side a white wire.
	vec3 tilt = amount * g + mg_g;
	tilt *= min(1.0, 0.45 / max(length(tilt), 1e-5));
	vec3 nb = normalize(n - tilt + scan_dn * (1.0 - 0.7 * streak));
	NORMAL = normalize((VIEW_MATRIX * vec4(nb, 0.0)).xyz);
	// A bumped normal turned away from the eye (a wall seen at grazing angles) shades black in flecks: bend it back
	// until it faces the eye a little (the usual view-facing clamp of normal-mapped shading).
	vec3 v_eye = normalize(-VERTEX);
	float nv = dot(NORMAL, v_eye);
	if (nv < 0.08) {
		NORMAL = normalize(NORMAL + v_eye * (0.08 - nv));
	}
	// Cavity occlusion from the same relief: its pits and grooves darker, so the near wall reads as rough stone.
	float cav = smoothstep(0.25, 0.75, h0);
	AO = (1.0 - 0.5 * crack) * mix(mix(0.7, 1.0, cav), 1.0, 0.6 * max(bed_floor, bank));
#if !defined(RT)
	// The sky's share (COLOR.a, by the distance to the openings): the raster's ambient comes from the sky, which deep
	// inside is hidden (the path tracer finds that itself).
	AO *= mix(0.08, 1.0, clamp(COLOR.a, 0.0, 1.0));
#endif
	if (debug_view == 1) {
		ALBEDO = vec3(streak, wet, floor_w);
		ROUGHNESS = 1.0;
		SPECULAR = 0.0;
	} else if (debug_view == 2) {
		ALBEDO = vec3(shells, crack, COLOR.b);
		ROUGHNESS = 1.0;
		SPECULAR = 0.0;
	} else if (debug_view >= 3) {
		// 3 the 16 m chunk grid, 4 the vertex colour, 5 the mesh normal, 6 the bumped normal; unlit.
		vec3 ck = floor(w_pos / 16.0);
		ALBEDO = debug_view == 3 ? fract(ck * vec3(0.37, 0.61, 0.83) + 0.1) : debug_view == 4 ? COLOR.rgb : debug_view == 5 ? w_nrm * 0.5 + 0.5 : debug_view == 7 ? vec3(fract(w_pos.z), step(0.5, fract(w_pos.z / 2.0)), fract(w_pos.x)) : nb * 0.5 + 0.5;
		EMISSION = ALBEDO;
		ALBEDO = vec3(0.0);
		ROUGHNESS = 1.0;
		SPECULAR = 0.0;
	}
}
)");
	default_wall.instantiate();
	default_wall->set_shader(sh);
	default_wall->set_shader_parameter("scallops_amount", float(scallops));
	default_wall->set_shader_parameter("debug_view", OS::get_singleton()->get_environment("CAVE_WALL_DEBUG").to_int());
	// The landscape's own rock colour where it has one (TerrainMaterial3D tm_rock_color), so the walls carry on the
	// cliff's rock into the cave.
	if (Ref<ShaderMaterial> gm = ground_material; gm.is_valid()) {
		const Variant rc = gm->get_shader_parameter("tm_rock_color");
		if (rc.get_type() == Variant::COLOR) {
			const Color lin = Color(rc).srgb_to_linear();
			default_wall->set_shader_parameter("rock_color", Vector3(lin.r, lin.g, lin.b));
		}
		const Variant sc = gm->get_shader_parameter("tm_sand_color");
		if (sc.get_type() == Variant::COLOR) {
			const Color lin = Color(sc).srgb_to_linear();
			default_wall->set_shader_parameter("sand_color", Vector3(lin.r, lin.g, lin.b) * 0.85);
		}
	}
	if (const TerrainGenerator3D *gen = _get_generator(); gen && gen->has_sea_result()) {
		default_wall->set_shader_parameter("sea_level", float(gen->get_sea_level()));
	}
	_apply_wall_scan();
	return default_wall;
}

// Chunks any passage, chamber or patch reaches inside the area; the patch chunks (whole, whatever the area: the
// landscape is open over all of the patch) also go in r_pinned; p_all_patches takes every cave's patch, near or not
// (streaming: the landscape's hole is open from any distance).
void CaveNetwork3D::_wanted(const AABB &p_area, HashSet<Vector3i> &r_want, HashSet<Vector3i> &r_pinned, bool p_all_patches) const {
	const TerrainGenerator3D *gen = _get_generator();
	auto add_box = [&](const AABB &p_b, bool p_whole) {
		const AABB b = p_whole ? p_b : p_b.intersection(p_area);
		if (!b.has_volume()) {
			return;
		}
		const Vector3i lo = Vector3i((b.position / chunk_size).floor()), hi = Vector3i((b.get_end() / chunk_size).floor());
		for (int z = lo.z; z <= hi.z; z++) {
			for (int y = lo.y; y <= hi.y; y++) {
				for (int x = lo.x; x <= hi.x; x++) {
					r_want.insert(Vector3i(x, y, z));
					if (p_whole) {
						r_pinned.insert(Vector3i(x, y, z));
					}
				}
			}
		}
	};
	for (const Cave &cv : caves) {
		if (!cv.bounds.grow(chunk_size).intersects(p_area)) {
			continue;
		}
		for (const Segment &sg : cv.segments) {
			AABB b(sg.a, Vector3());
			b.expand_to(sg.b);
			add_box(b.grow(MAX(sg.ra, sg.rb) * 2.0 + 1.5), false);
		}
		for (const Chamber &ch : cv.chambers) {
			add_box(AABB(ch.center - ch.radii, ch.radii * 2.0).grow(1.5), false);
		}
	}
	if (patch_radius <= 0.0) {
		return;
	}
	for (const Cave &cv : caves) {
		// The patch: from the foot to the top of the wall within its rectangle (its bounding circle).
		real_t lat, lo, hi, pr;
		_patch_rect(cv, lat, lo, hi, pr);
		if (!p_all_patches && !p_area.intersects(AABB(cv.entrance - Vector3(pr, 4.0, pr), Vector3(2.0 * pr, 8.0, 2.0 * pr)))) {
			continue;
		}
		real_t top = cv.entrance.y + 4.0;
		real_t foot = cv.entrance.y - 4.0;
		if (gen) {
			for (real_t dz = -pr; dz <= pr; dz += 2.0) {
				for (real_t dx = -pr; dx <= pr; dx += 2.0) {
					const real_t gh = gen->get_height(cv.entrance + Vector3(dx, 0, dz));
					top = MAX(top, gh + 1.0);
					foot = MIN(foot, gh - 1.0);
				}
			}
		}
		add_box(AABB(Vector3(cv.entrance.x - pr, foot, cv.entrance.z - pr), Vector3(2.0 * pr, top - foot, 2.0 * pr)), true);
	}
}

// The unit speleothem shapes. Stalactites take the shape Short, Baygents and Goldstein found for them ("Stalactite
// growth as a free-boundary problem", Physics of Fluids 2005): a long carrot taper from a flared base to a thin
// soda-straw drip tip, the same for all sizes. Stalagmites are candles with a rounded, splash-flattened top and a
// spread foot; columns are both, fused. Curtains are thin folded sheets hanging along an inclined roof, their lower
// edge scalloped into drip tips. Each kind has four variants: lumpy, bent, some fused twins, never a clean lathe.
// UV.y runs 0 at the base (roof or floor) to 1 at the tip, for the shader's wet tips and dark, muddy feet.
Ref<ArrayMesh> CaveNetwork3D::_spel_mesh(int p_kind, int p_variant) {
	const int key = p_kind * SPEL_VARIANTS + p_variant;
	if (spel_mesh[key].is_valid()) {
		return spel_mesh[key];
	}
	RandomPCG rng(uint32_t(p_kind * 977 + p_variant * 131 + 7));
	PackedVector3Array pv, pn;
	PackedVector2Array puv;
	PackedInt32Array pi;
	const uint32_t ns = uint32_t(key) * 7919u + 3u;
	// One turned tube along a bent axis, lumpy (3D noise on the radius, not rings); dir -1 hangs, +1 stands.
	auto tube = [&](real_t p_dir, real_t p_scale, const Vector3 &p_offset, real_t p_bend, real_t p_lean, auto &&p_radius) {
		const int R = 18, H = 44;
		const int base = pv.size();
		const real_t lean_a = rng.randf() * Math::TAU;
		const Vector2 lean(Math::cos(lean_a), Math::sin(lean_a));
		for (int j = 0; j <= H; j++) {
			const real_t t = real_t(j) / H;
			const Vector3 axis = p_offset + Vector3(lean.x * (p_lean * t + p_bend * t * t), p_dir * t * p_scale, lean.y * (p_lean * t + p_bend * t * t));
			for (int i = 0; i < R; i++) {
				const real_t a = Math::TAU * i / R;
				const Vector3 dir(Math::cos(a), 0, Math::sin(a));
				const real_t lump = 1.0 + 0.32 * (cave_fbm(dir * 1.4f + Vector3(0, t * 4.5f, 0), ns, 3) - 0.5f) + 0.12 * (cave_fbm(dir * 4.0f + Vector3(0, t * 14.0f, 0), ns + 1u, 2) - 0.5f);
				const real_t r = p_radius(t) * lump * p_scale;
				pv.push_back(axis + dir * r);
				puv.push_back(Vector2(real_t(i) / R, t));
			}
		}
		for (int j = 0; j <= H; j++) {
			for (int i = 0; i < R; i++) {
				const Vector3 du = pv[base + j * R + (i + 1) % R] - pv[base + j * R + (i + R - 1) % R];
				const Vector3 dv = pv[base + MIN(j + 1, H) * R + i] - pv[base + MAX(j - 1, 0) * R + i];
				Vector3 n = du.cross(dv);
				const Vector3 c = p_offset + Vector3(0, p_dir * real_t(j) / H * p_scale, 0);
				const Vector3 out = pv[base + j * R + i] - c;
				if (n.dot(Vector3(out.x, 0, out.z)) < 0.0) {
					n = -n;
				}
				pn.push_back(n.length_squared() > 1e-12f ? n.normalized() : Vector3(0, p_dir, 0));
			}
		}
		for (int j = 0; j < H; j++) {
			for (int i = 0; i < R; i++) {
				const int a = base + j * R + i, b = base + j * R + (i + 1) % R, c = base + (j + 1) * R + i, d = base + (j + 1) * R + (i + 1) % R;
				if (p_dir > 0.0) {
					pi.append_array({ a, b, c, b, d, c });
				} else {
					pi.append_array({ a, c, b, b, c, d });
				}
			}
		}
	};
	const real_t bend = (rng.randf() - 0.5) * 0.25, lean = (rng.randf() - 0.5) * 0.12;
	if (p_kind == SPEL_STALACTITE) {
		// The carrot: r = (1 - t)^0.9 flared at the base, down to a soda straw of a tenth of the base radius in the
		// last eighth, closed in a round drip tip.
		auto carrot = [](real_t t) -> real_t {
			const real_t body = Math::pow(MAX(1.0 - t, 0.0), 0.9) * (1.0 + 0.6 * Math::pow(MAX(1.0 - t, 0.0), 10.0));
			const real_t straw = 0.1 * Math::sqrt(MAX(1.0 - Math::pow((t - 0.86) / 0.14, 8.0), 0.0));
			return t < 0.86 ? MAX(body, real_t(0.1)) : straw;
		};
		tube(-1.0, 1.0, Vector3(), bend, lean, carrot);
		if (p_variant >= 2) {
			// Fused twins (and a third in the last variant): younger stalactites grown from the same crack.
			tube(-1.0, 0.55 + 0.2 * rng.randf(), Vector3(0.55, 0.0, 0.25), -bend, -lean, carrot);
			if (p_variant == 3) {
				tube(-1.0, 0.35 + 0.15 * rng.randf(), Vector3(-0.35, 0.0, 0.5), bend * 0.5, lean, carrot);
			}
		}
	} else if (p_kind == SPEL_STALAGMITE) {
		auto candle = [](real_t t) -> real_t {
			const real_t foot = 1.0 + 0.9 * Math::pow(MAX(1.0 - t, 0.0), 7.0); // spread on the floor
			const real_t top = Math::sqrt(MAX(1.0 - Math::pow(double(t), 6.0), 0.0)); // rounded, splash-flattened
			return 0.62 * foot * top;
		};
		tube(1.0, 1.0, Vector3(), bend * 0.5, lean, candle);
		if (p_variant == 3) {
			tube(1.0, 0.5, Vector3(0.6, 0.0, 0.2), 0.0, -lean, candle);
		}
	} else if (p_kind == SPEL_COLUMN) {
		auto column = [](real_t t) -> real_t {
			const double m = Math::abs(2.0 * t - 1.0);
			return 0.5 + 0.35 * Math::pow(m, 3.0) + 0.5 * Math::pow(m, 14.0);
		};
		tube(1.0, 1.0, Vector3(), 0.0, 0.0, column);
	} else {
		// A curtain: a sheet 1 long (x, -0.5..0.5) hanging 1 down, folded in z, 3 to 5 cm thick, its lower edge
		// scalloped into drip tips; built as two faces and a rim.
		const int U = 64, V = 20;
		const real_t thick = 0.02 + 0.01 * rng.randf();
		const real_t fold_f = 3.0 + 3.0 * rng.randf(), fold_a = 0.05 + 0.05 * rng.randf();
		auto depth = [&](real_t u) -> real_t {
			const real_t env = Math::sqrt(MAX(1.0 - Math::pow(2.0 * Math::abs(u), 4.0), 0.0));
			const real_t tips = 0.75 + 0.25 * Math::pow(Math::abs(Math::sin(u * Math::PI * (9.0 + p_variant * 2.0))), 0.5);
			return env * tips * (0.85 + 0.3 * (cave_fbm(Vector3(u * 6.0f, 0, 0), ns + 3u, 2) - 0.5f));
		};
		for (int side = 0; side < 2; side++) {
			const real_t sz = side == 0 ? 1.0 : -1.0;
			const int base = pv.size();
			for (int j = 0; j <= V; j++) {
				const real_t t = real_t(j) / V;
				for (int i = 0; i <= U; i++) {
					const real_t u = real_t(i) / U - 0.5;
					const real_t y = -t * depth(u);
					const real_t fold = fold_a * Math::sin(u * Math::TAU * fold_f + 1.3 * p_variant) * (0.4 + 0.6 * t);
					pv.push_back(Vector3(u, y, fold + sz * thick * (1.0 - 0.6 * t)));
					puv.push_back(Vector2(u + 0.5, t));
					// Normal: the fold's slope, facing this side.
					const real_t dz = fold_a * Math::TAU * fold_f * Math::cos(u * Math::TAU * fold_f + 1.3 * p_variant) * (0.4 + 0.6 * t);
					pn.push_back(Vector3(-dz * sz, 0.0, sz).normalized());
				}
			}
			for (int j = 0; j < V; j++) {
				for (int i = 0; i < U; i++) {
					const int a = base + j * (U + 1) + i, b = a + 1, c = a + (U + 1), d = c + 1;
					if (side == 0) {
						pi.append_array({ a, c, b, b, c, d });
					} else {
						pi.append_array({ a, b, c, b, d, c });
					}
				}
			}
		}
		// The rim along the lower edge joins the two faces.
		const int f0 = V * (U + 1), f1 = (V + 1) * (U + 1) + V * (U + 1);
		for (int i = 0; i < U; i++) {
			const int a = f0 + i, b = f0 + i + 1, c = f1 + i, d = f1 + i + 1;
			pi.append_array({ a, b, c, b, d, c });
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = pv;
	arrays[Mesh::ARRAY_NORMAL] = pn;
	arrays[Mesh::ARRAY_TEX_UV] = puv;
	arrays[Mesh::ARRAY_INDEX] = pi;
	spel_mesh[key].instantiate();
	spel_mesh[key]->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	if (spel_material.is_null()) {
		// Wet calcite: cream to amber, translucent-looking where thin, glossy where water runs (the tips and the
		// curtain edges), dark and muddy at the feet of standing forms, banded faintly with growth layers.
		Ref<Shader> sh;
		sh.instantiate();
		sh->set_code(R"(shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;
)" + BaseMaterial3D::get_camera_cutout_shader_code() + R"(
uniform vec3 calcite = vec3(0.58, 0.49, 0.37);
uniform vec3 amber = vec3(0.45, 0.30, 0.17);
uniform vec3 mud = vec3(0.16, 0.12, 0.09);
varying vec3 w_pos;
varying float up;
float h3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float vn(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(h3(i), h3(i + vec3(1, 0, 0)), f.x), mix(h3(i + vec3(0, 1, 0)), h3(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(h3(i + vec3(0, 0, 1)), h3(i + vec3(1, 0, 1)), f.x), mix(h3(i + vec3(0, 1, 1)), h3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p) { return 0.5 * vn(p) + 0.25 * vn(p * 2.03 + 7.0) + 0.125 * vn(p * 4.1 + 3.0); }
void vertex() {
	w_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	up = (MODEL_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).y; // < 0 never; the kind comes from the base height below
}
void fragment() {
	// The camera cut-out (world-links, 904b8caf): the hole through whatever stands between the camera and the player.
	if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
	float t = UV.y;
	float m = fbm(w_pos * 6.0);
	vec3 col = mix(calcite, amber, 0.25 + 0.5 * fbm(w_pos * 1.3 + 4.0));
	col *= 0.8 + 0.35 * m;
	// Growth layers, faint and irregular.
	col *= 0.92 + 0.08 * sin(t * 60.0 + 8.0 * m);
	// Wet: the tip (where the drop hangs) and the feet; the feet also take mud.
	float tip = smoothstep(0.7, 1.0, t);
	float foot = 1.0 - smoothstep(0.0, 0.18, t);
	col = mix(col, mud * (0.8 + 0.4 * m), foot * 0.75);
	float wet = max(tip, foot);
	ALBEDO = col * mix(1.0, 0.75, wet);
	ROUGHNESS = mix(0.5, 0.12, wet);
	SPECULAR = 0.6;
}
)");
		spel_material.instantiate();
		spel_material->set_shader(sh);
	}
	spel_mesh[key]->surface_set_material(0, spel_material);
	return spel_mesh[key];
}

// The landscape's material for the cave's ground, less its ground deform skirt. Under a GroundSurface3D (a beach's
// sand) the landscape's vertices go down by the skirt (0.5 m) so the patch draws over them; the patch is cut over the
// cave's hole like the landscape, so there the cave's ground is the only surface, and lowered with the rest it fell
// half a metre off the cave's walls: the sky showed through between them, shards of a sea arch's edge standing free
// against it. A copy with ground deform off keeps it where it was meshed (tucked 4 cm under the landscape and the
// patch where they overlap, _mesh_chunk).
Ref<Material> CaveNetwork3D::_cave_ground_material() {
	if (cave_ground_material.is_null() && ground_material.is_valid()) {
		bool has = false;
		ground_material->get("ground_deform_enabled", &has);
		Object *fresh = has ? ClassDB::instantiate(ground_material->get_class_name()) : nullptr;
		if (Material *m = Object::cast_to<Material>(fresh)) {
			// A fresh instance (it makes its own shader) with every stored property but the shader copied over: a
			// duplicate() would share the source's shader, whose code keeps the skirt.
			List<PropertyInfo> props;
			ground_material->get_property_list(&props);
			for (const PropertyInfo &pi : props) {
				if ((pi.usage & PROPERTY_USAGE_STORAGE) && pi.name != "shader" && !pi.name.begins_with("resource_") && pi.name != "script") {
					m->set(pi.name, ground_material->get(pi.name));
				}
			}
			m->set("ground_deform_enabled", false);
			cave_ground_material = Ref<Material>(m);
		} else {
			if (fresh) {
				memdelete(fresh);
			}
			cave_ground_material = ground_material;
		}
	}
	return cave_ground_material;
}

void CaveNetwork3D::_add_chunk(Chunk &p_chunk, const Ref<Material> &p_wall) {
	if (p_chunk.mesh.is_null()) {
		return;
	}
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_name(vformat("Chunk %d %d %d", p_chunk.key.x, p_chunk.key.y, p_chunk.key.z));
	mi->set_mesh(p_chunk.mesh);
	// The walls face into the passage, so from the sun (outside) every one is a back face, which the shadow pass culls:
	// the rock cast no shadow and the sun lit the passage through it in raster (the path tracer's shadow rays hit both
	// sides, so there it was dark). Both sides cast.
	mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_DOUBLE_SIDED);
	for (int sfc = 0; sfc < p_chunk.mesh->get_surface_count(); sfc++) {
		const bool is_ground = p_chunk.mesh->surface_get_name(sfc) == "ground";
		Ref<Material> gm = _cave_ground_material();
		if (is_ground && OS::get_singleton()->has_environment("CAVE_GROUND_DEBUG")) {
			// CAVE_GROUND_DEBUG: the network's own ground quads drawn flat red (to tell them from the landscape's).
			Ref<StandardMaterial3D> red;
			red.instantiate();
			red->set_albedo(Color(1, 0, 0));
			red->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
			gm = red;
		}
		mi->set_surface_override_material(sfc, is_ground && gm.is_valid() ? gm : p_wall);
	}
	add_child(mi);
	mi->set_global_transform(Transform3D());
	// Deep in the rock the sky does not reach (raster): an interior reflection probe over the chunk replaces the
	// environment's sky ambient and reflections with the cave's own dark ambient, as indoor probes do (Godot's
	// ReflectionProbe interior mode; the light-leak fix of interior volumes in Unreal and HDRP). It renders nothing
	// (cull mask 0), so it costs no captures. Over the entrance patch itself the probe stays off. The path tracer
	// gathers the real light anyway.
	if (cave_ambient_probes) {
		const AABB box(Vector3(p_chunk.key) * chunk_size, Vector3(chunk_size, chunk_size, chunk_size));
		real_t near_sky = 1e9;
		for (const Cave &cv : caves) {
			near_sky = MIN(near_sky, box.get_center().distance_to(cv.entrance));
			for (const Vector3 &bh : cv.blowholes) {
				near_sky = MIN(near_sky, box.get_center().distance_to(bh));
			}
		}
		// The sky's share falls off over the first tens of metres in (as the walls' COLOR.a does): the probe's
		// ambient goes from a dim daylight bounce at the mouth to the dark of the deep cave.
		const real_t sky = 1.0 - Math::smoothstep(real_t(6.0), real_t(40.0), real_t(MAX(near_sky - 0.5 * chunk_size, real_t(0.0))));
		if (near_sky > 0.6 * chunk_size) {
			ReflectionProbe *probe = memnew(ReflectionProbe);
			probe->set_name("Cave ambient");
			probe->set_size(Vector3(chunk_size, chunk_size, chunk_size) + Vector3(2, 2, 2));
			probe->set_blend_distance(2.0);
			probe->set_as_interior(true);
			probe->set_cull_mask(0);
			probe->set_update_mode(ReflectionProbe::UPDATE_ONCE);
			probe->set_ambient_mode(ReflectionProbe::AMBIENT_COLOR);
			probe->set_ambient_color(Color(0.035, 0.032, 0.028).lerp(Color(0.3, 0.3, 0.3), float(sky * sky)));
			probe->set_ambient_color_energy(1.0);
			mi->add_child(probe);
			probe->set_global_transform(Transform3D(Basis(), box.get_center()));
		}
	}
	if (collision) {
		StaticBody3D *body = memnew(StaticBody3D);
		CollisionShape3D *cs = memnew(CollisionShape3D);
		Ref<ConcavePolygonShape3D> shape;
		shape.instantiate();
		const Vector<Face3> faces = p_chunk.mesh->get_faces();
		PackedVector3Array fv;
		fv.resize(faces.size() * 3);
		for (int fi = 0; fi < faces.size(); fi++) {
			for (int k = 0; k < 3; k++) {
				fv.write[fi * 3 + k] = faces[fi].vertex[k];
			}
		}
		shape->set_faces(fv);
		shape->set_backface_collision_enabled(true);
		cs->set_shape(shape);
		body->add_child(cs);
		mi->add_child(body);
	}
	static const char *spel_names[SPEL_KINDS] = { "Stalactites", "Stalagmites", "Columns", "Curtains" };
	for (int k = 0; k < SPEL_KINDS * SPEL_VARIANTS; k++) {
		if (p_chunk.spel[k].is_empty()) {
			continue;
		}
		Ref<MultiMesh> mm;
		mm.instantiate();
		mm->set_transform_format(MultiMesh::TRANSFORM_3D);
		mm->set_mesh(_spel_mesh(k / SPEL_VARIANTS, k % SPEL_VARIANTS));
		mm->set_instance_count(int(p_chunk.spel[k].size()));
		for (int i = 0; i < p_chunk.spel[k].size(); i++) {
			mm->set_instance_transform(i, p_chunk.spel[k][i]);
		}
		MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
		mmi->set_name(vformat("%s %d", spel_names[k / SPEL_VARIANTS], k % SPEL_VARIANTS));
		mmi->set_multimesh(mm);
		mi->add_child(mmi);
	}
	if (p_chunk.rim_mesh.is_valid()) {
		MeshInstance3D *rim = memnew(MeshInstance3D);
		rim->set_name("Rimstone");
		rim->set_mesh(p_chunk.rim_mesh);
		rim->set_surface_override_material(0, _rim_material());
		mi->add_child(rim);
	}
	p_chunk.pool_water.clear();
	p_chunk.pool_water.resize(p_chunk.pools.size());
	p_chunk.node = mi;
}

// A pool's live water: the fork's water surface (shadows, refraction and transmission as every other water body),
// cut to the pool's outline, no wind under the ground; a plain sheet without the PhysX module. Each is a ripple
// simulation of its own, so only the pools nearest the camera get one (_pool_water_update).
Node3D *CaveNetwork3D::_make_pool_water(const RimPool &p_pool, int p_index) const {
	PackedVector3Array sv, sn;
	PackedInt32Array si;
	sv.push_back(Vector3());
	for (int r = 0; r < p_pool.outline.size(); r++) {
		sv.push_back(Vector3(p_pool.outline[r].x, 0.0, p_pool.outline[r].y));
	}
	const int nr = p_pool.outline.size();
	for (int r = 0; r < nr; r++) {
		// Clockwise seen from above (Godot's front faces).
		si.push_back(0);
		si.push_back(1 + (r + 1) % nr);
		si.push_back(1 + r);
	}
	sn.resize(sv.size());
	for (int r = 0; r < sv.size(); r++) {
		sn.write[r] = Vector3(0, 1, 0);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = sv;
	arrays[Mesh::ARRAY_NORMAL] = sn;
	arrays[Mesh::ARRAY_INDEX] = si;
	Ref<ArrayMesh> sheet;
	sheet.instantiate();
	sheet->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	Node3D *w = ClassDB::class_exists("PhysXWaterSurface3D") ? Object::cast_to<Node3D>(ClassDB::instantiate("PhysXWaterSurface3D")) : nullptr;
	if (w) {
		w->set("surface_mesh", sheet);
		w->set("grid_resolution", 32);
		w->set("water_level", 0.0);
		w->set("depth", MAX(p_pool.depth, real_t(0.02)));
		// The real floor under each cell, so the water thins out toward its rim (a constant depth up to the rim
		// drew the sheet as a tinted slab with a hard edge); the rays start just above the water, under the roof.
		w->set("seabed_from_floor", true);
		w->set("seabed_probe_height", 0.15);
		w->set("render_extent", 0.0);
		w->set("wind_speed", 0.0);
		w->set("follow_weather", false);
		// Underground: no sky to mirror, no sun for caustics; one ripple step per drawn frame, so a slow frame never
		// makes each pool catch up on several physics ticks.
		w->set("raster_reflections", false);
		w->set("caustics_enabled", false);
		w->set("step_mode", 1);
	} else {
		MeshInstance3D *smi = memnew(MeshInstance3D);
		Ref<StandardMaterial3D> still;
		still.instantiate();
		still->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
		still->set_albedo(Color(0.02, 0.03, 0.03, 0.25));
		still->set_roughness(0.02);
		smi->set_mesh(sheet);
		smi->set_surface_override_material(0, still);
		w = smi;
	}
	w->set_name(vformat("Pool %d", p_index));
	w->set_meta("level", p_pool.center.y);
	return w;
}

// Live water on the rimstone_water_max pools nearest the camera within rimstone_water_radius; the rest go dry to
// the eye (their calcite lining still shows) until the camera comes near.
void CaveNetwork3D::_pool_water_update() {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (now - pool_water_usec < 250000 && pool_water_usec != 0) {
		return;
	}
	pool_water_usec = now;
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	struct Near {
		Chunk *chunk;
		int index;
		real_t d2;
		bool operator<(const Near &p_o) const { return d2 < p_o.d2; }
	};
	LocalVector<Near> near;
	const real_t r2 = rimstone_water_radius * rimstone_water_radius;
	for (KeyValue<Vector3i, Chunk> &kv : chunks) {
		Chunk &ch = kv.value;
		if (ch.pool_water.size() != ch.pools.size()) {
			ch.pool_water.resize(ch.pools.size());
		}
		for (uint32_t k = 0; k < ch.pools.size(); k++) {
			const real_t d2 = cam ? cam->get_global_position().distance_squared_to(ch.pools[k].center) : 0.0;
			if (rimstone_water && ch.node && cam && d2 < r2) {
				near.push_back({ &ch, int(k), d2 });
			}
		}
	}
	near.sort();
	HashSet<uint64_t> keep;
	for (uint32_t k = 0; k < near.size() && int(k) < rimstone_water_max; k++) {
		keep.insert(uint64_t(uintptr_t(near[k].chunk)) * 4096u + uint64_t(near[k].index));
	}
	for (KeyValue<Vector3i, Chunk> &kv : chunks) {
		Chunk &ch = kv.value;
		for (uint32_t k = 0; k < ch.pools.size(); k++) {
			const bool want = keep.has(uint64_t(uintptr_t(&ch)) * 4096u + uint64_t(k));
			Node3D *have = ch.pool_water[k].is_valid() ? Object::cast_to<Node3D>(ObjectDB::get_instance(ch.pool_water[k])) : nullptr;
			if (want && !have && ch.node) {
				Node3D *w = _make_pool_water(ch.pools[k], int(k));
				// Placed before it enters the tree: the water lays out its grid where it is when it enters (placed
				// after, its grid stayed at the chunk's origin, metres away from its sheet).
				w->set_transform(ch.node->get_global_transform().affine_inverse() * Transform3D(Basis(), ch.pools[k].center));
				ch.node->add_child(w);
				ch.pool_water[k] = w->get_instance_id();
			} else if (!want && have) {
				have->queue_free();
				ch.pool_water[k] = ObjectID();
			}
		}
	}
}

// The network's own PhysXCaveMist3D (godot_physx, built with Flow) when it has sea caves, called by name so the
// module builds without it.
// The sea drawn inside the sea caves (PhysXSeaCaveWater3D, with the PhysX module): the surge's water as the river's
// surface along each passage. Made while the network has sea caves and sea_surge is on.
void CaveNetwork3D::_update_sea_water_node() {
	Node *n = get_sea_water_node();
	bool any_sea = false;
	for (const Cave &cv : caves) {
		any_sea = any_sea || cv.sea;
	}
	if (!sea_water || !sea_surge || !any_sea) {
		if (n) {
			n->queue_free();
		}
		sea_water_node = ObjectID();
		return;
	}
	if (n || !ClassDB::class_exists("PhysXSeaCaveWater3D")) {
		return;
	}
	Node3D *node = Object::cast_to<Node3D>(ClassDB::instantiate("PhysXSeaCaveWater3D"));
	if (!node) {
		return;
	}
	node->set_name("SeaWater");
	add_child(node, false, INTERNAL_MODE_BACK);
	node->set("cave_network", node->get_path_to(this));
	sea_water_node = node->get_instance_id();
}

void CaveNetwork3D::_update_mist_node() {
	Node *n = get_sea_mist_node();
	bool any_sea = false;
	for (const Cave &cv : caves) {
		any_sea = any_sea || cv.sea;
	}
	if (!sea_mist || !any_sea) {
		if (n) {
			n->queue_free();
		}
		mist_node = ObjectID();
		return;
	}
	if (n || !ClassDB::class_exists("PhysXCaveMist3D")) {
		return;
	}
	Object *obj = ClassDB::instantiate("PhysXCaveMist3D");
	Node3D *node = Object::cast_to<Node3D>(obj);
	if (!node) {
		if (obj) {
			memdelete(obj);
		}
		return;
	}
	node->set_name("SeaMist");
	add_child(node, false, INTERNAL_MODE_BACK);
	node->set("cave_network", node->get_path_to(this));
	mist_node = node->get_instance_id();
}

// Vadose streams (docs/ideas/rocks.md, "Cave streams"): above the water table the water a cave takes in runs down
// the trench floors of its keyhole and canyon passages (Palmer 2007, "Cave Geology"; Ford and Williams 2007), and
// sinks where the passage reaches the water table. Runs of joined trench segments at least 8 m long; most carry
// a stream, the rest are abandoned (dry) trenches.
void CaveNetwork3D::_mark_streams(Cave &r_cave, uint32_t p_seed) const {
	if (r_cave.sea) {
		return;
	}
	RandomPCG rng(uint64_t(p_seed) * 0x9E3779B97F4A7C15ull + 0x5851F42D4C957F2Dull);
	const uint32_t n = r_cave.segments.size();
	uint32_t k = 0;
	while (k < n) {
		const PassageType ty = r_cave.segments[k].type;
		if (ty != PASSAGE_KEYHOLE && ty != PASSAGE_CANYON) {
			k++;
			continue;
		}
		uint32_t e = k;
		real_t len = r_cave.segments[k].a.distance_to(r_cave.segments[k].b);
		while (e + 1 < n && (r_cave.segments[e + 1].type == PASSAGE_KEYHOLE || r_cave.segments[e + 1].type == PASSAGE_CANYON) && r_cave.segments[e + 1].a.distance_squared_to(r_cave.segments[e].b) < 1e-4f) {
			e++;
			len += r_cave.segments[e].a.distance_to(r_cave.segments[e].b);
		}
		const bool wet = len >= 8.0 && rng.randf() < 0.65f;
		for (uint32_t j = k; j <= e; j++) {
			r_cave.segments[j].stream = wet;
		}
		k = e + 1;
	}
}

void CaveNetwork3D::_update_stream_nodes() {
	if (!streams_dirty) {
		return;
	}
	streams_dirty = false;
	for (const ObjectID &id : stream_nodes) {
		if (Node *nd = ObjectDB::get_instance<Node>(id)) {
			nd->queue_free();
		}
	}
	stream_nodes.clear();
	for (const ObjectID &id : clast_nodes) {
		if (Node *nd = ObjectDB::get_instance<Node>(id)) {
			nd->queue_free();
		}
	}
	clast_nodes.clear();
	if (!cave_streams || !ClassDB::class_exists("PhysXRiver3D")) {
		return;
	}
	for (const Cave &cv : caves) {
		const uint32_t n = cv.segments.size();
		uint32_t k = 0;
		while (k < n) {
			if (!cv.segments[k].stream) {
				k++;
				continue;
			}
			uint32_t e = k;
			while (e + 1 < n && cv.segments[e + 1].stream && cv.segments[e + 1].a.distance_squared_to(cv.segments[e].b) < 1e-4f) {
				e++;
			}
			// The water surface in the channel along the run, every ~1.5 m.
			LocalVector<Vector3> pts;
			LocalVector<float> wid, dep;
			real_t len = 0.0;
			for (uint32_t j = k; j <= e; j++) {
				const Segment &sg = cv.segments[j];
				Vector3 t = sg.b - sg.a;
				const real_t sl = t.length();
				if (sl < 1e-4f) {
					continue;
				}
				len += sl;
				t /= sl;
				const Vector3 u_axis = t.cross(Vector3(0, 1, 0)).normalized();
				const Vector3 v_axis = u_axis.cross(t);
				const int steps = MAX(1, int(Math::ceil(sl / 1.5)));
				for (int st = (j == k ? 0 : 1); st <= steps; st++) {
					const real_t lc = sl * real_t(st) / real_t(steps);
					const real_t r = Math::lerp(real_t(sg.ra), real_t(sg.rb), lc / sl);
					const Vector3 line = sg.a + t * lc;
					real_t floor_v;
					cave_profile(sg.type, 0.0, 0.0, r, floor_v);
					const real_t ch = cave_stream_half_width(sg.type, r);
					pts.push_back(line + u_axis * cave_stream_u(line, uint32_t(seed), ch) + v_axis * (floor_v - cave_stream_cut(r) + cave_stream_depth(r)));
					// Wide enough that its edges run under the banks: the washed floor rises to the fill between 0.7 and
					// 1.3 half-widths and meets the water's level at about 1.0 (cut 0.15 r, depth 0.08 r), so a narrower ribbon ended in the air
					// over the bed as a cut edge.
					wid.push_back(float(2.0 * ch * 1.3));
					dep.push_back(float(cave_stream_depth(r)));
				}
			}
			k = e + 1;
			if (pts.size() < 3) {
				continue;
			}
			if (pts[0].y < pts[pts.size() - 1].y) { // run it downhill
				pts.invert();
				wid.invert();
				dep.invert();
			}
			Object *obj = ClassDB::instantiate("PhysXRiver3D");
			Node3D *river = Object::cast_to<Node3D>(obj);
			if (!river) {
				if (obj) {
					memdelete(obj);
				}
				return;
			}
			Ref<Curve3D> curve;
			curve.instantiate();
			PackedFloat32Array widths, depths;
			for (uint32_t j = 0; j < pts.size(); j++) {
				curve->add_point(pts[j]);
				widths.push_back(wid[j]);
				depths.push_back(dep[j]);
			}
			river->set_name("CaveStream");
			// The water meets the real bed: rays from just above the surface (under the passage's roof) measure the
			// channel across each section, so the stream thins to its edges against the stones and sand instead of
			// ending along the ribbon's straight sides as a slab of the given depth.
			river->set("snap_to_ground", true);
			river->set("ground_probe_height", 0.3);
			// Past the banks a ray starting inside the rock goes on down through it to a passage below; a stream
			// a metre or so deep finds its bed within 3 m, and none past the banks reads as dry.
			river->set("ground_probe_depth", 3.0);
			// The waterline is cut between the ribbon's samples: at a river's 1 m by 12 across it ran in straight
			// segments up a cave stream's steep banks (hard edges, a sheet left over a bank) under the path tracer.
			river->set("step_length", 0.35);
			river->set("cross_segments", 32);
			river->set("carve", false);
			river->set("raster_reflections", false); // underground: nothing to reflect but the walls (as the pools)
			river->set("contact_wetness", false);
			river->set("fall_mist", false);
			river->set("fall_min_height", 1.0);
			river->set("discharge", MIN(0.15, 0.01 + 0.04 * len / 50.0));
			river->set("widths", widths);
			river->set("depths", depths);
			river->set("curve", curve);
			add_child(river, false, INTERNAL_MODE_BACK);
			river->set_global_transform(Transform3D());
			stream_nodes.push_back(river->get_instance_id());
			_scatter_clasts(pts, wid, dep, uint32_t(seed) * 2654435761u + k * 97u);
		}
	}
}

// A stream's bed stones (docs/ideas/rocks.md, "Cave streams"): real rounded clasts, the rock generator's cobbles,
// scattered over the channel under the water. The flow sorts them (Bridge 2003, "Rivers and Floodplains", ch. 4): the
// coarsest in the thread of the flow, finer toward the margins; they lie on their flat sides, a third to a half sunk in
// the sand, never through each other, and lean upstream on each other (imbrication, about 15 degrees). Their shapes
// span the run's rounding (subrounded to well rounded, Krumbein's chart), with a few washed in from outside the
// cave. Against each wall's foot lie angular spalls fallen from it. Drawn in MultiMeshes of about six metres of
// channel each, out to 25 m from the eye (beyond that the bed's shader carries the gravel).
void CaveNetwork3D::_scatter_clasts(const LocalVector<Vector3> &p_pts, const LocalVector<float> &p_wid, const LocalVector<float> &p_dep, uint32_t p_seed) {
	if (p_pts.size() < 2) {
		return;
	}
	// The library: kCobbles limestone cobbles, kAllo allogenic ones (sandstone, granite, basalt), kChips spalls.
	const int kCobbles = 8, kAllo = 3, kChips = 3;
	if (clast_library.is_empty()) {
		for (int i = 0; i < kCobbles + kAllo + kChips; i++) {
			Ref<RockGenerator> g;
			g.instantiate();
			if (i < kCobbles) {
				g->set_rock_type(RockGenerator::ROCK_LIMESTONE);
				g->set_family(RockGenerator::FAMILY_COBBLE);
				// From subrounded to well rounded: 0.6 to 3.5 abrasion lengths of transport.
				g->set_transport_distance(RockGenerator::get_lithology(RockGenerator::ROCK_LIMESTONE).abrasion_length * (0.6 + 2.9 * real_t(i) / real_t(kCobbles - 1)));
			} else if (i < kCobbles + kAllo) {
				const RockGenerator::RockType at[3] = { RockGenerator::ROCK_SANDSTONE, RockGenerator::ROCK_GRANITE, RockGenerator::ROCK_BASALT };
				g->set_rock_type(at[i - kCobbles]);
				g->set_family(RockGenerator::FAMILY_COBBLE);
			} else {
				g->set_rock_type(RockGenerator::ROCK_LIMESTONE);
				g->set_family(RockGenerator::FAMILY_SCREE);
			}
			g->set_seed(int(seed) * 31 + 1009 + i);
			Ref<ArrayMesh> m = g->generate();
			if (m.is_null()) {
				clast_library.clear();
				return;
			}
			clast_library.push_back(m);
		}
	}
	const int nl = clast_library.size();
	// Each shape's half height (local y) and how far its lowest point sits below its origin, per unit scale.
	LocalVector<real_t> half_h, low;
	for (int i = 0; i < nl; i++) {
		const Vector3 ax = clast_library[i]->get_meta("rock_axes", Vector3(1.4, 0.6, 1.0));
		half_h.push_back(ax.y);
		low.push_back(-real_t(float(clast_library[i]->get_meta("rock_bottom", -0.6f))));
	}
	RandomPCG rng(p_seed);
	const real_t group_len = 6.0;
	LocalVector<LocalVector<Transform3D>> xf;
	LocalVector<LocalVector<Color>> cu;
	xf.resize(nl);
	cu.resize(nl);
	real_t along = 0.0, group_start = 0.0;
	auto flush = [&]() {
		for (int s = 0; s < nl; s++) {
			if (xf[s].is_empty()) {
				continue;
			}
			Ref<MultiMesh> mm;
			mm.instantiate();
			mm->set_transform_format(MultiMesh::TRANSFORM_3D);
			mm->set_use_custom_data(true);
			mm->set_mesh(clast_library[s]);
			mm->set_instance_count(xf[s].size());
			for (uint32_t i = 0; i < xf[s].size(); i++) {
				mm->set_instance_transform(i, xf[s][i]);
				mm->set_instance_custom_data(i, cu[s][i]);
			}
			MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
			mmi->set_name("StreamClasts");
			mmi->set_multimesh(mm);
			mmi->set_visibility_range_end(25.0);
			mmi->set_visibility_range_end_margin(3.0);
			mmi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
			add_child(mmi, false, INTERNAL_MODE_BACK);
			mmi->set_global_transform(Transform3D());
			clast_nodes.push_back(mmi->get_instance_id());
			xf[s].clear();
			cu[s].clear();
		}
	};
	// The stones placed so far, by 15 cm cell (x, z, footprint radius), so none goes through another.
	HashMap<int64_t, LocalVector<Vector3>> placed;
	const real_t cell = 0.15;
	auto key = [&](real_t x, real_t z) -> int64_t {
		return (int64_t(Math::floor(x / cell)) << 32) ^ (int64_t(Math::floor(z / cell)) & 0xffffffff);
	};
	auto clear_of = [&](real_t x, real_t z, real_t rad) -> bool {
		const int64_t cx = int64_t(Math::floor(x / cell)), cz = int64_t(Math::floor(z / cell));
		for (int64_t i = -1; i <= 1; i++) {
			for (int64_t k = -1; k <= 1; k++) {
				HashMap<int64_t, LocalVector<Vector3>>::Iterator it = placed.find(((cx + i) << 32) ^ ((cz + k) & 0xffffffff));
				if (!it) {
					continue;
				}
				for (const Vector3 &o : it->value) {
					const real_t dx = o.x - x, dz = o.y - z;
					if (dx * dx + dz * dz < Math::pow(0.85 * (o.z + rad), 2.0)) {
						return false;
					}
				}
			}
		}
		return true;
	};
	for (uint32_t j = 0; j + 1 < p_pts.size(); j++) {
		const Vector3 a = p_pts[j], b = p_pts[j + 1];
		Vector3 t = b - a;
		const real_t sl = t.length();
		if (sl < 1e-3f) {
			continue;
		}
		t /= sl;
		const Vector3 side = t.cross(Vector3(0, 1, 0)).normalized();
		const Vector3 down = Vector3(t.x, 0, t.z).normalized(); // downstream on the level
		FieldSource src;
		AABB box(a, Vector3());
		box.expand_to(b);
		_gather(box.grow(3.0), src);
		// The floor under (x, z): the field crosses from air (negative) to fill between y_top and y_bot.
		auto floor_at = [&](real_t x, real_t z, real_t y_top, real_t y_bot) -> real_t {
			if (_air(src, Vector3(x, y_top, z)) > 0.0 || _air(src, Vector3(x, y_bot, z)) < 0.0) {
				return Math::NaN;
			}
			for (int it = 0; it < 14; it++) {
				const real_t m = 0.5 * (y_top + y_bot);
				if (_air(src, Vector3(x, m, z)) < 0.0) {
					y_top = m;
				} else {
					y_bot = m;
				}
			}
			return 0.5 * (y_top + y_bot);
		};
		auto put = [&](int p_shape, const Vector3 &p_at, const Basis &p_rot, real_t p_sc, real_t p_sink, real_t p_ground, real_t p_wet) {
			// Rests on its lowest point, then sunk a share of its height into the fill.
			const Vector3 pos(p_at.x, p_at.y + low[p_shape] * p_sc - p_sink * 2.0 * half_h[p_shape] * p_sc, p_at.z);
			xf[p_shape].push_back(Transform3D(p_rot.scaled(Vector3(p_sc, p_sc, p_sc)), pos));
			cu[p_shape].push_back(Color(p_ground, p_wet, p_sc, rng.randf() * 0.98));
		};
		const real_t hw0 = 0.5 * real_t(p_wid[j]) / 1.3, hw1 = 0.5 * real_t(p_wid[j + 1]) / 1.3;
		const real_t water0 = a.y, water1 = b.y;
		// Darts over the channel: about one try per 3.5 cm square (the spacing test thins them).
		const int tries = int(sl * (hw0 + hw1) / 0.0012);
		for (int n = 0; n < tries; n++) {
			const real_t f = rng.randf();
			const real_t hw = Math::lerp(hw0, hw1, f);
			const real_t u = (rng.randf() * 2.0 - 1.0) * hw;
			const real_t mid = 1.0 - Math::abs(u) / MAX(hw, real_t(0.05)); // 1 in the thread, 0 at the margin
			if (rng.randf() > 0.15 + 0.45 * mid) {
				continue; // sand between
			}
			const real_t size = (0.02 + 0.07 * mid * mid) * (0.6 + 0.8 * rng.randf());
			const real_t sc = 0.5 * size; // b axis 2 units
			const Vector3 c = a.lerp(b, f) + side * u + down * (rng.randf() - 0.5) * 0.04;
			const real_t rad = 1.2 * sc;
			if (!clear_of(c.x, c.z, rad)) {
				continue;
			}
			const real_t water = Math::lerp(water0, water1, f);
			const real_t dep = Math::lerp(real_t(p_dep[j]), real_t(p_dep[j + 1]), f);
			const real_t fy = floor_at(c.x, c.z, water + 0.3, water - dep - 0.5);
			if (Math::is_nan(fy)) {
				continue;
			}
			placed[key(c.x, c.z)].push_back(Vector3(c.x, c.z, rad));
			Basis bs = Basis(Vector3(0, 1, 0), rng.randf() * Math::TAU);
			// Imbrication: the upstream end tucked down, leaning on the stone above.
			const float draw_1 = rng.randf();
			const float draw_2 = rng.randf();
			bs = Basis(side, -Math::deg_to_rad(8.0 + 14.0 * draw_1) * (draw_2 < 0.75 ? 1.0 : -0.4)) * bs;
			// Allogenic stones one in eight.
			const int shape = rng.randf() < 0.125 ? kCobbles + int(rng.rand() % uint32_t(kAllo)) : int(rng.rand() % uint32_t(kCobbles));
			// Washed clean: no soil contact band (its ground height well below), a thin biofilm only.
			put(shape, Vector3(c.x, fy, c.z), bs, sc, 0.3 + 0.2 * rng.randf(), fy - 1.0, 0.6);
		}
		// Spalls at each wall's foot, on the bank: find the wall across the floor a hand above the fill.
		for (real_t s = 0.15; s < sl; s += 0.35) {
			const real_t f = s / sl;
			const Vector3 c0 = a.lerp(b, f);
			const real_t hw = Math::lerp(hw0, hw1, f);
			const real_t dep = Math::lerp(real_t(p_dep[j]), real_t(p_dep[j + 1]), f);
			for (int sd = -1; sd <= 1; sd += 2) {
				real_t uw = -1.0;
				for (real_t uu = 0.5 * hw; uu < 4.0 * hw + 1.5; uu += 0.04) {
					if (_air(src, c0 + side * (real_t(sd) * uu) + Vector3(0, 0.25 - dep, 0)) > 0.0) {
						uw = uu;
						break;
					}
				}
				if (uw < 0.0) {
					continue;
				}
				const int count = int(rng.rand() % 3u);
				for (int q = 0; q < count; q++) {
					const float draw_3 = rng.randf();
					const float draw_4 = rng.randf();
					const real_t size = 0.03 + 0.11 * draw_3 * draw_4;
					const real_t sc = 0.5 * size;
					const real_t uu = uw - 0.02 - (0.05 + 0.3 * rng.randf()) * (0.5 + size * 4.0);
					const Vector3 c = c0 + side * (real_t(sd) * uu) + down * (rng.randf() - 0.5) * 0.3;
					if (!clear_of(c.x, c.z, 1.2 * sc)) {
						continue;
					}
					const real_t fy = floor_at(c.x, c.z, c0.y + 0.6, c0.y - dep - 0.5);
					if (Math::is_nan(fy)) {
						continue;
					}
					placed[key(c.x, c.z)].push_back(Vector3(c.x, c.z, 1.2 * sc));
					// Fallen any way up, tilted by the bank and by landing on each other.
					Basis bs = Basis(Vector3(0, 1, 0), rng.randf() * Math::TAU);
					const float draw_5 = rng.randf();
					const float draw_6 = rng.randf();
					const float draw_7 = rng.randf();
					bs = Basis(Vector3(draw_7 - 0.5, 0, draw_6 - 0.5).normalized(), Math::deg_to_rad(10.0 + 25.0 * draw_5)) * bs;
					// Not fresh white chips: silt from the floods coats them and banks round their feet (contact band).
					const float draw_8 = rng.randf();
					const uint32_t draw_9 = rng.rand();
					put(kCobbles + kAllo + int(draw_9 % uint32_t(kChips)), Vector3(c.x, fy, c.z), bs, sc, 0.35 + 0.2 * draw_8, fy, fy < c0.y + 0.02 ? 0.6 : 0.3);
				}
			}
		}
		along += sl;
		if (along - group_start > group_len) {
			flush();
			group_start = along;
		}
	}
	flush();
}

void CaveNetwork3D::set_cave_streams(bool p_enable) {
	cave_streams = p_enable;
	streams_dirty = true;
	if (is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
		_update_stream_nodes();
	}
}

int CaveNetwork3D::get_stream_count() const {
	int c = 0;
	for (const ObjectID &id : stream_nodes) {
		c += ObjectDB::get_instance(id) ? 1 : 0;
	}
	return c;
}

void CaveNetwork3D::set_sea_mist(bool p_enable) {
	sea_mist = p_enable;
	if (is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
		_update_mist_node();
	}
}

int CaveNetwork3D::get_rimstone_water_count() const {
	int n = 0;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		for (const ObjectID &id : kv.value.pool_water) {
			n += id.is_valid() && ObjectDB::get_instance(id) ? 1 : 0;
		}
	}
	return n;
}

int CaveNetwork3D::get_rimstone_pool_count() const {
	int n = 0;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		n += kv.value.node ? int(kv.value.pools.size()) : 0;
	}
	return n;
}

// Each meshed pool: center (its water level in y), depth, outline (xz round the center).
Array CaveNetwork3D::get_rimstone_pools() const {
	Array out;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		if (!kv.value.node) {
			continue;
		}
		for (const RimPool &pl : kv.value.pools) {
			Dictionary d;
			d["center"] = pl.center;
			d["depth"] = pl.depth;
			d["outline"] = pl.outline;
			out.push_back(d);
		}
	}
	return out;
}

// Rimstone calcite: cream to amber, laid in thin growth layers parallel to the crest (horizontal), wet and smooth
// everywhere (water spills over it), a little rougher and paler on the dry back of a dam's ends.
Ref<Material> CaveNetwork3D::_rim_material() {
	if (rim_material.is_valid()) {
		return rim_material;
	}
	Ref<Shader> sh;
	sh.instantiate();
	sh->set_code(R"(shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;
)" + BaseMaterial3D::get_camera_cutout_shader_code() + R"(
uniform vec3 calcite = vec3(0.52, 0.45, 0.35);
uniform vec3 amber = vec3(0.36, 0.24, 0.13);
uniform vec3 floor_tint = vec3(0.46, 0.38, 0.28); // the flowstone floor round the pools (the wall shader's), which the apron's thin edge takes on
varying vec3 w_pos;
float h3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float vn(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(h3(i), h3(i + vec3(1, 0, 0)), f.x), mix(h3(i + vec3(0, 1, 0)), h3(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(h3(i + vec3(0, 0, 1)), h3(i + vec3(1, 0, 1)), f.x), mix(h3(i + vec3(0, 1, 1)), h3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p) { return 0.5 * vn(p) + 0.25 * vn(p * 2.03 + 7.0) + 0.125 * vn(p * 4.1 + 3.0); }
void vertex() {
	w_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}
// Relief: growth layers (millimetres, horizontal) and the knobbly micro-rims on the downstream face.
float relief(vec3 p) {
	return 0.5 * sin(p.y * 900.0 + 6.0 * vn(p * 30.0)) * 0.15 + 0.6 * vn(p * 70.0) + 0.3 * vn(p * 180.0);
}
void fragment() {
	// The camera cut-out (world-links, 904b8caf): the hole through whatever stands between the camera and the player.
	if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
	float m = fbm(w_pos * 8.0);
	vec3 col = mix(calcite, amber, 0.2 + 0.55 * fbm(w_pos * 1.7 + 4.0));
	col *= 0.85 + 0.3 * m;
	col *= 0.93 + 0.07 * sin(w_pos.y * 900.0 + 6.0 * vn(w_pos * 30.0));
	// The downstream face darker and more amber (the spill carries the colour), the crest palest.
	col = mix(col, amber * (0.8 + 0.3 * m), 0.45 * smoothstep(0.55, 1.0, UV.y));
	col *= 0.8 + 0.25 * vn(vec3(UV.x * 6.0, 0.0, 0.0));
	// The apron's outer edge is a film of calcite over the floor: the floor's colour shows through it, so the dam
	// grows out of the floor with no edge line where the two meet (the edge wandering with the spill's lobes).
	col = mix(col, floor_tint * (0.85 + 0.3 * m), smoothstep(0.7, 1.0, UV.y + 0.12 * (vn(w_pos * 14.0) - 0.5)));
	// Wet over the crest and the downstream face (the spill), damp at the ends.
	float wet = smoothstep(0.05, 0.4, UV.y) * (0.6 + 0.4 * m);
	ALBEDO = col * mix(1.0, 0.78, wet);
	ROUGHNESS = mix(0.55, 0.12, wet);
	SPECULAR = 0.55;
	float e = 0.0015;
	float h0 = relief(w_pos);
	vec3 g = vec3(relief(w_pos + vec3(e, 0, 0)) - h0, relief(w_pos + vec3(0, e, 0)) - h0, relief(w_pos + vec3(0, 0, e)) - h0) / e;
	vec3 n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	g -= n * dot(g, n);
	float near = 1.0 - smoothstep(1.0, 4.0, length(VERTEX));
	NORMAL = normalize((VIEW_MATRIX * vec4(normalize(n - 0.0012 * near * g), 0.0)).xyz);
}
)");
	rim_material.instantiate();
	rim_material->set_shader(sh);
	return rim_material;
}

// The landscape opens over each patch (less a 1.5 m ring the patch overlaps), once per cave.
// Where the passage's air reaches the ground: the ground surface sampled round the entrance, and every point of it the
// passage holds clear of the surface (its air more than 0.3 m past it) must lie in the patch, which draws the ground
// itself and holes the landscape. Outside it the landscape is drawn, and there it would stand in the passage: a sea
// arch opening wider or further out than the mouth's square showed the cliff's heightfield through it from behind (a
// pale strip). The beach in front of a sea cave, its floor a few centimetres under the sand, stays the landscape's.
void CaveNetwork3D::_fit_patch(Cave &r_cave) const {
	const TerrainGenerator3D *gen = _get_generator();
	if (!gen || patch_radius <= 0.0) {
		return;
	}
	const real_t reach = 40.0;
	FieldSource src;
	for (const Segment &sg : r_cave.segments) {
		src.segments.push_back(&sg);
	}
	for (const Chamber &ch : r_cave.chambers) {
		src.chambers.push_back(&ch);
	}
	const Vector3 o = Vector3(r_cave.out.x, 0, r_cave.out.z).normalized();
	const Vector3 s = Vector3(-o.z, 0, o.x);
	real_t lat = 0.0, lo = 0.0, hi = 0.0;
	int hits = 0;
	for (real_t a = -reach; a <= reach; a += 0.5) {
		for (real_t l = -reach; l <= reach; l += 0.5) {
			Vector3 p = r_cave.entrance + o * a + s * l;
			p.y = gen->get_height(p);
			if (_air(src, p) < -0.3) {
				lat = MAX(lat, Math::abs(l));
				lo = MIN(lo, a);
				hi = MAX(hi, a);
				hits++;
			}
		}
	}
	if (hits > 0) {
		// 5 m beyond the last such point: the hole is 1.5 m inside the patch, a metre more covers the 0.5 m grid and
		// the worn lip the smooth union rounds there, and the rest lets the ground's crest relief (_rock), which
		// fades in from 2 to 3.5 m inside the patch, reach full strength where the cave's side meets the ground. At
		// 2.5 m the lower end of that crease stayed straight, a pale streak down to the water.
		r_cave.fit_lat = lat + 5.0;
		r_cave.fit_lo = lo - 5.0;
		r_cave.fit_hi = hi + 5.0;
	}
	if (OS::get_singleton()->has_environment("CAVE_PATCH_DEBUG")) {
		print_line(vformat("cave patch fit at %s out %s: %d ground points in the passage's air, half width %.1f, along %.1f..%.1f (square half %.1f)", r_cave.entrance, o, hits, r_cave.fit_lat, r_cave.fit_lo, r_cave.fit_hi, _patch_half(r_cave)));
	}
}

void CaveNetwork3D::_open_holes() {
	TerrainGenerator3D *gen = _get_generator();
	if (!gen || patch_radius <= 1.5) {
		return;
	}
	for (Cave &cv : caves) {
		if (cv.holed) {
			continue;
		}
		real_t lat, lo, hi, bound;
		_patch_rect(cv, lat, lo, hi, bound);
		const Vector3 o = Vector3(cv.out.x, 0, cv.out.z).normalized();
		const Basis b(Vector3(-o.z, 0, o.x) * (lat - 1.5), Vector3(0, 500.0, 0), o * (0.5 * (hi - lo) - 1.5));
		gen->add_hole(Transform3D(b, cv.entrance + o * (0.5 * (hi + lo)) + Vector3(0, 490.0, 0)));
		for (const Vector3 &bh : cv.blowholes) {
			// The blowhole's mouth: a round-ish box a little inside the shaft's top, so the shaft's own wall meets the
			// ground's edge.
			const real_t br = 0.9;
			gen->add_hole(Transform3D(Basis().scaled(Vector3(br, 6.0, br)), bh));
		}
		cv.holed = true;
	}
}

int CaveNetwork3D::build_meshes(const AABB &p_area) {
	_stream_finish(true);
	built_by_call = true;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	HashSet<Vector3i> want, pinned;
	_wanted(p_area, want, pinned);
	mesh_gen = _get_generator();
	CaveMeshJob job;
	job.net = this;
	for (const Vector3i &k : want) {
		if (!chunks.has(k)) {
			job.keys.push_back(k);
			job.cells.push_back(mesh_cell);
		}
	}
	job.made.resize(job.keys.size());
	for (uint32_t i = 0; i < job.made.size(); i++) {
		job.out.push_back(&job.made[i]);
	}
	if (!job.keys.is_empty()) {
		WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&_mesh_job, &job, int(job.keys.size()), -1, true, "CaveNetwork3D meshes");
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	}
	const Ref<Material> wm = _wall_material();
	int count = 0;
	for (Chunk &ch : job.made) {
		ch.pinned = pinned.has(ch.key);
		_add_chunk(ch, wm);
		// Empty chunks are kept too (no node), so they are not meshed again.
		chunks.insert(ch.key, ch);
		count += ch.node ? 1 : 0;
	}
	_open_holes();
	last_mesh_usec = OS::get_singleton()->get_ticks_usec() - t0;
	return count;
}

// The grid a chunk wants with the camera at p_focus: near_mesh_cell when its box comes within near_mesh_radius
// (+ p_slack, so a refined chunk is not coarsened again the moment the focus steps past the radius).
real_t CaveNetwork3D::_cell_for(const Vector3i &p_key, const Vector3 &p_focus, real_t p_slack) const {
	if (near_mesh_cell <= 0.0 || near_mesh_cell >= mesh_cell - 1e-4) {
		return mesh_cell;
	}
	const Vector3 lo = Vector3(p_key) * chunk_size, hi = lo + Vector3(chunk_size, chunk_size, chunk_size);
	const Vector3 q(CLAMP(p_focus.x, lo.x, hi.x), CLAMP(p_focus.y, lo.y, hi.y), CLAMP(p_focus.z, lo.z, hi.z));
	return q.distance_to(p_focus) <= near_mesh_radius + p_slack ? near_mesh_cell : mesh_cell;
}

// Remeshes the meshed chunks round p_center on the near grid (waits for them); returns how many.
int CaveNetwork3D::refine_meshes(const Vector3 &p_center) {
	_stream_finish(true);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	CaveMeshJob job;
	job.net = this;
	auto cell_of = [&](const Vector3i &k) { return _cell_for(k, p_center); };
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		const real_t want = _cell_for(kv.key, p_center);
		const uint8_t fade = want < mesh_cell - 1e-4 ? _fade_faces(kv.key, cell_of) : 0;
		if (kv.value.node && (kv.value.cell != want || kv.value.fine_fade != fade)) {
			job.keys.push_back(kv.key);
			job.cells.push_back(want);
			job.fades.push_back(fade);
		}
	}
	if (job.keys.is_empty()) {
		return 0;
	}
	mesh_gen = _get_generator();
	job.made.resize(job.keys.size());
	for (uint32_t i = 0; i < job.made.size(); i++) {
		job.out.push_back(&job.made[i]);
	}
	WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_native_group_task(&_mesh_job, &job, int(job.keys.size()), -1, true, "CaveNetwork3D refine");
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	const Ref<Material> wm = _wall_material();
	for (Chunk &ch : job.made) {
		_replace_chunk(ch, wm);
	}
	last_mesh_usec = OS::get_singleton()->get_ticks_usec() - t0;
	return int(job.keys.size());
}

// Puts a freshly meshed chunk in, in place of the one it remeshes (keeping that one's pinning).
void CaveNetwork3D::_replace_chunk(Chunk &p_chunk, const Ref<Material> &p_wall) {
	if (Chunk *old = chunks.getptr(p_chunk.key)) {
		p_chunk.pinned = p_chunk.pinned || old->pinned;
		if (old->node) {
			old->node->queue_free();
		}
		chunks.erase(p_chunk.key);
	}
	_add_chunk(p_chunk, p_wall);
	chunks.insert(p_chunk.key, p_chunk);
}

void CaveNetwork3D::set_follow_target(const NodePath &p_path) {
	follow_target = p_path;
	streamed = false;
	if (is_inside_tree()) {
		set_process_internal(true);
	}
}

// What streaming follows: follow_target, else (as the weather, the ground and the other world systems) the viewport's
// current camera, unless build_meshes() was called and the caller owns the meshes, or in the editor.
const Node3D *CaveNetwork3D::_stream_target() const {
	if (!follow_target.is_empty()) {
		return Object::cast_to<Node3D>(get_node_or_null(follow_target));
	}
	if (built_by_call || Engine::get_singleton()->is_editor_hint() || !is_inside_tree() || !get_viewport()) {
		return nullptr;
	}
	return get_viewport()->get_camera_3d();
}

// One step of streaming: integrate a finished batch, else start the next one when the target has moved 4 m (or
// nothing streamed yet). Freed: chunks past stream_radius plus one chunk, unless pinned.
void CaveNetwork3D::_stream_update() {
	if (stream_job) {
		if (!WorkerThreadPool::get_singleton()->is_group_task_completed(stream_group)) {
			return;
		}
		_stream_finish(true);
	}
	const Node3D *target = _stream_target();
	if (!target || caves.is_empty()) {
		return;
	}
	const Vector3 p = target->get_global_position();
	if (streamed && p.distance_to(stream_from) < 4.0) {
		return;
	}
	stream_from = p;
	streamed = true;
	const real_t r = stream_radius;
	const real_t half = chunk_size * 0.5;
	auto centre = [&](const Vector3i &k) { return (Vector3(k) + Vector3(0.5, 0.5, 0.5)) * chunk_size; };
	// Free the far ones.
	LocalVector<Vector3i> drop;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		if (!kv.value.pinned && centre(kv.key).distance_to(p) > r + chunk_size * 1.8) {
			drop.push_back(kv.key);
		}
	}
	for (const Vector3i &k : drop) {
		if (chunks[k].node) {
			chunks[k].node->queue_free();
		}
		chunks.erase(k);
	}
	// Mesh the near ones (nearest first, so the batch fills in from the target outwards).
	HashSet<Vector3i> want, pinned;
	_wanted(AABB(p - Vector3(r, r, r), Vector3(2.0 * r, 2.0 * r, 2.0 * r)), want, pinned, true);
	LocalVector<Vector3i> keys;
	LocalVector<real_t> cells;
	LocalVector<uint8_t> fades;
	// Each chunk's grid after this batch: the new one for those remeshed, else the one it has (or will get).
	HashMap<Vector3i, real_t> next_cell;
	for (const Vector3i &k : want) {
		if (!(pinned.has(k) || centre(k).distance_to(p) <= r + half)) {
			continue;
		}
		const real_t cw = _cell_for(k, p);
		const Chunk *have = chunks.getptr(k);
		if (have) {
			// Meshed already: remeshed only to refine it near the target, or to coarsen it again well past the radius.
			const bool keep = have->cell == cw || !have->node || (have->cell == near_mesh_cell && _cell_for(k, p, 4.0) == near_mesh_cell);
			if (keep) {
				next_cell.insert(k, have->cell);
				continue;
			}
		}
		keys.push_back(k);
		next_cell.insert(k, cw);
	}
	auto cell_of = [&](const Vector3i &k) {
		if (const real_t *t = next_cell.getptr(k)) {
			return *t;
		}
		const Chunk *ch = chunks.getptr(k);
		return ch ? ch->cell : _cell_for(k, p);
	};
	// A refined chunk kept as it is is remeshed too when a neighbour's grid changes under its faded faces.
	const uint32_t n_new = keys.size();
	for (const KeyValue<Vector3i, real_t> &kv : next_cell) {
		const Chunk *have = chunks.getptr(kv.key);
		if (have && have->node && kv.value < mesh_cell - 1e-4 && have->cell == kv.value && have->fine_fade != _fade_faces(kv.key, cell_of)) {
			bool queued = false;
			for (uint32_t i = 0; i < n_new && !queued; i++) {
				queued = keys[i] == kv.key;
			}
			if (!queued) {
				keys.push_back(kv.key);
			}
		}
	}
	_open_holes();
	if (keys.is_empty()) {
		return;
	}
	struct Near {
		Vector3 p;
		real_t cs = 16.0;
		bool operator()(const Vector3i &a, const Vector3i &b) const {
			return ((Vector3(a) + Vector3(0.5, 0.5, 0.5)) * cs).distance_squared_to(p) < ((Vector3(b) + Vector3(0.5, 0.5, 0.5)) * cs).distance_squared_to(p);
		}
	};
	SortArray<Vector3i, Near> sorter;
	sorter.compare.p = p;
	sorter.compare.cs = chunk_size;
	sorter.sort(keys.ptr(), keys.size());
	for (const Vector3i &k : keys) {
		const real_t cw = cell_of(k);
		cells.push_back(cw);
		fades.push_back(cw < mesh_cell - 1e-4 ? _fade_faces(k, cell_of) : 0);
	}
	mesh_gen = _get_generator();
	stream_job = memnew(CaveMeshJob);
	stream_job->net = this;
	stream_job->keys = keys;
	stream_job->cells = cells;
	stream_job->fades = fades;
	stream_job->pinned = pinned;
	stream_job->made.resize(keys.size());
	for (uint32_t i = 0; i < keys.size(); i++) {
		stream_job->out.push_back(&stream_job->made[i]);
	}
	stream_group = WorkerThreadPool::get_singleton()->add_native_group_task(&_mesh_job, stream_job, int(keys.size()), -1, false, "CaveNetwork3D streaming");
}

// Waits for the batch in flight; p_keep adds its chunks, else drops them (the caves changed under it).
void CaveNetwork3D::_stream_finish(bool p_keep) {
	if (!stream_job) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(stream_group);
	if (p_keep && is_inside_tree()) {
		const Ref<Material> wm = _wall_material();
		for (Chunk &ch : stream_job->made) {
			const Chunk *have = chunks.getptr(ch.key);
			if (have && have->cell == ch.cell) {
				continue;
			}
			ch.pinned = stream_job->pinned.has(ch.key);
			_replace_chunk(ch, wm);
		}
	}
	memdelete(stream_job);
	stream_job = nullptr;
	stream_group = -1;
}

void CaveNetwork3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			WorldContracts::register_water(this);
			add_to_group(SNAME("water_clippers")); // the sea is cut inside the sea caves (get_water_clip_capsules)
		} break;
		case NOTIFICATION_READY: {
			set_process_internal(true); // streaming round the follow target; live water on the nearest pools
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!follow_target.is_empty() || !built_by_call) {
				_stream_update();
			}
			if (!Engine::get_singleton()->is_editor_hint()) {
				_pool_water_update();
				_update_mist_node();
				_update_sea_water_node();
				_update_stream_nodes();
				_surge_update(get_process_delta_time());
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			WorldContracts::unregister_water(this);
			_stream_finish(false);
		} break;
		case NOTIFICATION_PREDELETE: {
			_stream_finish(false);
		} break;
	}
}

void CaveNetwork3D::clear_meshes() {
	_stream_finish(false);
	streamed = false;
	for (KeyValue<Vector3i, Chunk> &kv : chunks) {
		if (kv.value.node) {
			kv.value.node->queue_free();
		}
	}
	chunks.clear();
}

int CaveNetwork3D::get_speleothem_count() const {
	int n = 0;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		for (int k = 0; k < SPEL_KINDS * SPEL_VARIANTS; k++) {
			n += kv.value.node ? int(kv.value.spel[k].size()) : 0;
		}
	}
	return n;
}

int CaveNetwork3D::get_mesh_chunk_count() const {
	int n = 0;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		n += kv.value.node ? 1 : 0;
	}
	return n;
}

int CaveNetwork3D::get_mesh_triangle_count() const {
	int n = 0;
	for (const KeyValue<Vector3i, Chunk> &kv : chunks) {
		n += kv.value.triangles;
	}
	return n;
}

void CaveNetwork3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_cave", "entrance", "out"), &CaveNetwork3D::add_cave);
	ClassDB::bind_method(D_METHOD("clear_caves"), &CaveNetwork3D::clear_caves);
	ClassDB::bind_method(D_METHOD("add_sea_cave", "entrance", "out"), &CaveNetwork3D::add_sea_cave);
	ClassDB::bind_method(D_METHOD("find_sea_entrances", "rect", "max"), &CaveNetwork3D::find_sea_entrances, DEFVAL(4));
	ClassDB::bind_method(D_METHOD("is_sea_cave", "cave"), &CaveNetwork3D::is_sea_cave);
	ClassDB::bind_method(D_METHOD("get_blowholes", "cave"), &CaveNetwork3D::get_blowholes);
	ClassDB::bind_method(D_METHOD("set_sea_surge", "enable"), &CaveNetwork3D::set_sea_surge);
	ClassDB::bind_method(D_METHOD("get_sea_surge"), &CaveNetwork3D::get_sea_surge);
	ClassDB::bind_method(D_METHOD("set_surge_damping", "metres"), &CaveNetwork3D::set_surge_damping);
	ClassDB::bind_method(D_METHOD("get_surge_damping"), &CaveNetwork3D::get_surge_damping);
	ClassDB::bind_method(D_METHOD("get_sea_cave_water", "cave"), &CaveNetwork3D::get_sea_cave_water);
	ClassDB::bind_method(D_METHOD("get_blowhole_spout", "cave"), &CaveNetwork3D::get_blowhole_spout);
	ClassDB::bind_method(D_METHOD("step_sea_surge", "delta"), &CaveNetwork3D::step_sea_surge);
	ClassDB::bind_method(D_METHOD("get_cave_count"), &CaveNetwork3D::get_cave_count);
	ClassDB::bind_method(D_METHOD("get_segments", "cave"), &CaveNetwork3D::get_segments);
	ClassDB::bind_method(D_METHOD("get_chambers", "cave"), &CaveNetwork3D::get_chambers);
	ClassDB::bind_method(D_METHOD("get_key_points", "cave"), &CaveNetwork3D::get_key_points);
	ClassDB::bind_method(D_METHOD("find_entrances", "rect", "max"), &CaveNetwork3D::find_entrances, DEFVAL(8));
	ClassDB::bind_method(D_METHOD("get_last_build_msec"), &CaveNetwork3D::get_last_build_msec);
	ClassDB::bind_method(D_METHOD("get_last_sample_count"), &CaveNetwork3D::get_last_sample_count);

	ClassDB::bind_method(D_METHOD("build_meshes", "area"), &CaveNetwork3D::build_meshes);
	ClassDB::bind_method(D_METHOD("clear_meshes"), &CaveNetwork3D::clear_meshes);
	ClassDB::bind_method(D_METHOD("get_mesh_chunk_count"), &CaveNetwork3D::get_mesh_chunk_count);
	ClassDB::bind_method(D_METHOD("is_streaming"), &CaveNetwork3D::is_streaming);
	ClassDB::bind_method(D_METHOD("get_speleothem_count"), &CaveNetwork3D::get_speleothem_count);
	ClassDB::bind_method(D_METHOD("get_rimstone_pool_count"), &CaveNetwork3D::get_rimstone_pool_count);
	ClassDB::bind_method(D_METHOD("get_rimstone_pools"), &CaveNetwork3D::get_rimstone_pools);
	ClassDB::bind_method(D_METHOD("set_rimstone", "amount"), &CaveNetwork3D::set_rimstone);
	ClassDB::bind_method(D_METHOD("get_rimstone"), &CaveNetwork3D::get_rimstone);
	ClassDB::bind_method(D_METHOD("set_rimstone_water", "enable"), &CaveNetwork3D::set_rimstone_water);
	ClassDB::bind_method(D_METHOD("get_rimstone_water"), &CaveNetwork3D::get_rimstone_water);
	ClassDB::bind_method(D_METHOD("set_rimstone_water_radius", "metres"), &CaveNetwork3D::set_rimstone_water_radius);
	ClassDB::bind_method(D_METHOD("get_rimstone_water_radius"), &CaveNetwork3D::get_rimstone_water_radius);
	ClassDB::bind_method(D_METHOD("set_rimstone_water_max", "count"), &CaveNetwork3D::set_rimstone_water_max);
	ClassDB::bind_method(D_METHOD("get_rimstone_water_max"), &CaveNetwork3D::get_rimstone_water_max);
	ClassDB::bind_method(D_METHOD("get_rimstone_water_count"), &CaveNetwork3D::get_rimstone_water_count);
	ClassDB::bind_method(D_METHOD("set_cave_streams", "enable"), &CaveNetwork3D::set_cave_streams);
	ClassDB::bind_method(D_METHOD("get_cave_streams"), &CaveNetwork3D::get_cave_streams);
	ClassDB::bind_method(D_METHOD("get_stream_count"), &CaveNetwork3D::get_stream_count);
	ClassDB::bind_method(D_METHOD("set_sea_mist", "enable"), &CaveNetwork3D::set_sea_mist);
	ClassDB::bind_method(D_METHOD("get_sea_mist"), &CaveNetwork3D::get_sea_mist);
	ClassDB::bind_method(D_METHOD("set_sea_water", "enable"), &CaveNetwork3D::set_sea_water);
	ClassDB::bind_method(D_METHOD("get_sea_water"), &CaveNetwork3D::get_sea_water);
	ClassDB::bind_method(D_METHOD("get_sea_water_node"), &CaveNetwork3D::get_sea_water_node);
	ClassDB::bind_method(D_METHOD("get_water_clip_capsules"), &CaveNetwork3D::get_water_clip_capsules);
	ClassDB::bind_method(D_METHOD("get_sea_mist_node"), &CaveNetwork3D::get_sea_mist_node);
	ClassDB::bind_method(D_METHOD("set_scallops", "amount"), &CaveNetwork3D::set_scallops);
	ClassDB::bind_method(D_METHOD("get_scallops"), &CaveNetwork3D::get_scallops);
	ClassDB::bind_method(D_METHOD("set_speleothems", "amount"), &CaveNetwork3D::set_speleothems);
	ClassDB::bind_method(D_METHOD("get_speleothems"), &CaveNetwork3D::get_speleothems);
	ClassDB::bind_method(D_METHOD("set_follow_target", "path"), &CaveNetwork3D::set_follow_target);
	ClassDB::bind_method(D_METHOD("get_follow_target"), &CaveNetwork3D::get_follow_target);
	ClassDB::bind_method(D_METHOD("set_stream_radius", "metres"), &CaveNetwork3D::set_stream_radius);
	ClassDB::bind_method(D_METHOD("get_stream_radius"), &CaveNetwork3D::get_stream_radius);
	ClassDB::bind_method(D_METHOD("get_mesh_triangle_count"), &CaveNetwork3D::get_mesh_triangle_count);
	ClassDB::bind_method(D_METHOD("get_last_mesh_msec"), &CaveNetwork3D::get_last_mesh_msec);
	ClassDB::bind_method(D_METHOD("get_rock_distance", "position"), &CaveNetwork3D::get_rock_distance);
	ClassDB::bind_method(D_METHOD("get_meshed_rock_distance", "position"), &CaveNetwork3D::get_meshed_rock_distance);
	ClassDB::bind_method(D_METHOD("set_mesh_cell", "metres"), &CaveNetwork3D::set_mesh_cell);
	ClassDB::bind_method(D_METHOD("get_mesh_cell"), &CaveNetwork3D::get_mesh_cell);
	ClassDB::bind_method(D_METHOD("set_near_mesh_cell", "metres"), &CaveNetwork3D::set_near_mesh_cell);
	ClassDB::bind_method(D_METHOD("get_near_mesh_cell"), &CaveNetwork3D::get_near_mesh_cell);
	ClassDB::bind_method(D_METHOD("set_near_mesh_radius", "metres"), &CaveNetwork3D::set_near_mesh_radius);
	ClassDB::bind_method(D_METHOD("get_near_mesh_radius"), &CaveNetwork3D::get_near_mesh_radius);
	ClassDB::bind_method(D_METHOD("refine_meshes", "center"), &CaveNetwork3D::refine_meshes);
	ClassDB::bind_method(D_METHOD("set_cave_ambient_probes", "enable"), &CaveNetwork3D::set_cave_ambient_probes);
	ClassDB::bind_method(D_METHOD("get_cave_ambient_probes"), &CaveNetwork3D::get_cave_ambient_probes);
	ClassDB::bind_method(D_METHOD("set_patch_radius", "metres"), &CaveNetwork3D::set_patch_radius);
	ClassDB::bind_method(D_METHOD("get_patch_radius"), &CaveNetwork3D::get_patch_radius);
	ClassDB::bind_method(D_METHOD("set_roughness", "value"), &CaveNetwork3D::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &CaveNetwork3D::get_roughness);
	ClassDB::bind_method(D_METHOD("set_collision", "enable"), &CaveNetwork3D::set_collision);
	ClassDB::bind_method(D_METHOD("has_collision"), &CaveNetwork3D::has_collision);
	ClassDB::bind_method(D_METHOD("set_wall_material", "material"), &CaveNetwork3D::set_wall_material);
	ClassDB::bind_method(D_METHOD("get_wall_material"), &CaveNetwork3D::get_wall_material);
	ClassDB::bind_method(D_METHOD("set_ground_material", "material"), &CaveNetwork3D::set_ground_material);
	ClassDB::bind_method(D_METHOD("load_scan_set", "dir"), &CaveNetwork3D::load_scan_set);
	ClassDB::bind_method(D_METHOD("get_ground_material"), &CaveNetwork3D::get_ground_material);

	ClassDB::bind_method(D_METHOD("set_generator", "path"), &CaveNetwork3D::set_generator);
	ClassDB::bind_method(D_METHOD("get_generator"), &CaveNetwork3D::get_generator);
	ClassDB::bind_method(D_METHOD("set_rock_field", "path"), &CaveNetwork3D::set_rock_field);
	ClassDB::bind_method(D_METHOD("get_rock_field"), &CaveNetwork3D::get_rock_field);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &CaveNetwork3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &CaveNetwork3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_cave_length", "metres"), &CaveNetwork3D::set_cave_length);
	ClassDB::bind_method(D_METHOD("get_cave_length"), &CaveNetwork3D::get_cave_length);
	ClassDB::bind_method(D_METHOD("set_sample_spacing", "metres"), &CaveNetwork3D::set_sample_spacing);
	ClassDB::bind_method(D_METHOD("get_sample_spacing"), &CaveNetwork3D::get_sample_spacing);
	ClassDB::bind_method(D_METHOD("set_bedding_spacing", "metres"), &CaveNetwork3D::set_bedding_spacing);
	ClassDB::bind_method(D_METHOD("get_bedding_spacing"), &CaveNetwork3D::get_bedding_spacing);
	ClassDB::bind_method(D_METHOD("set_cover", "metres"), &CaveNetwork3D::set_cover);
	ClassDB::bind_method(D_METHOD("get_cover"), &CaveNetwork3D::get_cover);
	ClassDB::bind_method(D_METHOD("set_gamma", "gamma"), &CaveNetwork3D::set_gamma);
	ClassDB::bind_method(D_METHOD("get_gamma"), &CaveNetwork3D::get_gamma);
	ClassDB::bind_method(D_METHOD("set_tortuosity", "value"), &CaveNetwork3D::set_tortuosity);
	ClassDB::bind_method(D_METHOD("get_tortuosity"), &CaveNetwork3D::get_tortuosity);
	ClassDB::bind_method(D_METHOD("set_side_passages", "count"), &CaveNetwork3D::set_side_passages);
	ClassDB::bind_method(D_METHOD("get_side_passages"), &CaveNetwork3D::get_side_passages);
	ClassDB::bind_method(D_METHOD("set_chamber_chance", "chance"), &CaveNetwork3D::set_chamber_chance);
	ClassDB::bind_method(D_METHOD("get_chamber_chance"), &CaveNetwork3D::get_chamber_chance);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "generator", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "TerrainGenerator3D"), "set_generator", "get_generator");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "rock_field", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "RockField3D"), "set_rock_field", "get_rock_field");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_GROUP("Network", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cave_length", PROPERTY_HINT_RANGE, "20,2000,1,suffix:m"), "set_cave_length", "get_cave_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sample_spacing", PROPERTY_HINT_RANGE, "2,50,0.5,suffix:m"), "set_sample_spacing", "get_sample_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bedding_spacing", PROPERTY_HINT_RANGE, "2,200,0.5,suffix:m"), "set_bedding_spacing", "get_bedding_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cover", PROPERTY_HINT_RANGE, "1,100,0.5,suffix:m"), "set_cover", "get_cover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gamma", PROPERTY_HINT_RANGE, "0.5,10,0.05"), "set_gamma", "get_gamma");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tortuosity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_tortuosity", "get_tortuosity");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "side_passages", PROPERTY_HINT_RANGE, "0,64,1"), "set_side_passages", "get_side_passages");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "chamber_chance", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_chamber_chance", "get_chamber_chance");

	ADD_GROUP("Meshes", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mesh_cell", PROPERTY_HINT_RANGE, "0.05,4,0.01,suffix:m"), "set_mesh_cell", "get_mesh_cell");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cave_ambient_probes"), "set_cave_ambient_probes", "get_cave_ambient_probes");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "near_mesh_cell", PROPERTY_HINT_RANGE, "0,4,0.01,suffix:m"), "set_near_mesh_cell", "get_near_mesh_cell");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "near_mesh_radius", PROPERTY_HINT_RANGE, "0,64,0.5,suffix:m"), "set_near_mesh_radius", "get_near_mesh_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "patch_radius", PROPERTY_HINT_RANGE, "0,100,0.5,suffix:m"), "set_patch_radius", "get_patch_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,4,0.01"), "set_roughness", "get_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scallops", PROPERTY_HINT_RANGE, "0,3,0.01"), "set_scallops", "get_scallops");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speleothems", PROPERTY_HINT_RANGE, "0,4,0.01"), "set_speleothems", "get_speleothems");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rimstone", PROPERTY_HINT_RANGE, "0,1.6,0.01"), "set_rimstone", "get_rimstone");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rimstone_water"), "set_rimstone_water", "get_rimstone_water");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rimstone_water_radius", PROPERTY_HINT_RANGE, "0,100,0.5,suffix:m"), "set_rimstone_water_radius", "get_rimstone_water_radius");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "rimstone_water_max", PROPERTY_HINT_RANGE, "0,64,1"), "set_rimstone_water_max", "get_rimstone_water_max");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cave_streams"), "set_cave_streams", "get_cave_streams");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sea_mist"), "set_sea_mist", "get_sea_mist");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sea_water"), "set_sea_water", "get_sea_water");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sea_surge"), "set_sea_surge", "get_sea_surge");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "surge_damping", PROPERTY_HINT_RANGE, "1,500,1,suffix:m"), "set_surge_damping", "get_surge_damping");
	ADD_SIGNAL(MethodInfo("blowhole_spout", PropertyInfo(Variant::INT, "cave"), PropertyInfo(Variant::VECTOR3, "position"), PropertyInfo(Variant::FLOAT, "speed")));
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collision"), "set_collision", "has_collision");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "wall_material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_wall_material", "get_wall_material");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "ground_material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_ground_material", "get_ground_material");
	ADD_GROUP("Streaming", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "follow_target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_follow_target", "get_follow_target");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_radius", PROPERTY_HINT_RANGE, "8,512,1,suffix:m"), "set_stream_radius", "get_stream_radius");

	BIND_ENUM_CONSTANT(PASSAGE_ENTRANCE);
	BIND_ENUM_CONSTANT(PASSAGE_TUBE);
	BIND_ENUM_CONSTANT(PASSAGE_BED);
	BIND_ENUM_CONSTANT(PASSAGE_KEYHOLE);
	BIND_ENUM_CONSTANT(PASSAGE_CANYON);
	BIND_ENUM_CONSTANT(PASSAGE_SHAFT);
	BIND_ENUM_CONSTANT(PASSAGE_SEA);
	BIND_ENUM_CONSTANT(PASSAGE_MAX);
}
