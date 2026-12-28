/**************************************************************************/
/*  hair_cards.cpp                                                        */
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

#include "hair_cards.h"

#include "core/math/random_pcg.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"

namespace {

// A strand resampled to p_m points evenly by length.
void resample(const Vector3 *p_p, int p_n, int p_m, Vector3 *r_out) {
	if (p_n <= 1) {
		for (int i = 0; i < p_m; i++) {
			r_out[i] = p_n == 1 ? p_p[0] : Vector3();
		}
		return;
	}
	float total = 0.0f;
	for (int i = 1; i < p_n; i++) {
		total += p_p[i].distance_to(p_p[i - 1]);
	}
	int seg = 1;
	float done = 0.0f; // length up to point seg - 1
	float seg_len = p_p[1].distance_to(p_p[0]);
	for (int k = 0; k < p_m; k++) {
		const float target = total * float(k) / float(MAX(p_m - 1, 1));
		while (seg < p_n - 1 && done + seg_len < target) {
			done += seg_len;
			seg++;
			seg_len = p_p[seg].distance_to(p_p[seg - 1]);
		}
		const float f = seg_len > 1e-9f ? CLAMP((target - done) / seg_len, 0.0f, 1.0f) : 0.0f;
		r_out[k] = p_p[seg - 1].lerp(p_p[seg], f);
	}
}

// The rotation taking unit a to unit b, applied to v.
Vector3 rotate_between(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_v) {
	const Vector3 axis = p_a.cross(p_b);
	const float s = axis.length();
	const float c = p_a.dot(p_b);
	if (s < 1e-7f) {
		return p_v;
	}
	const Vector3 k = axis / s;
	return p_v * c + k.cross(p_v) * s + k * k.dot(p_v) * (1.0f - c);
}

Vector3 any_perpendicular(const Vector3 &p_t) {
	const Vector3 a = Math::abs(p_t.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
	return p_t.cross(a).normalized();
}

constexpr int FEATURE_POINTS = 8; // points per strand compared in the clustering

// A bake, finished or still running on a worker thread.
struct CachedBake {
	Ref<HairCardBake> bake;
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	uint64_t used = 0; // the lookup that last asked for it
	bool taken = false; // by a node, so the next one uses it again
};

struct BakeTask {
	PackedVector3Array points;
	PackedInt32Array counts;
	int cards = 0;
	int samples = 0;
	float root_width = 0.0f;
	float tip_width = 0.0f;
	CachedBake *into = nullptr;

	static void run(void *p_task) {
		BakeTask *t = static_cast<BakeTask *>(p_task);
		t->into->bake = HairCardBake::bake(t->points, t->counts, t->cards, t->samples, t->root_width, t->tip_width);
		memdelete(t);
	}
};

// Bakes that no node holds are kept up to this many (a few tens of kilobytes each), for a scene that comes back.
constexpr uint32_t UNUSED_BAKES_KEPT = 16;

Mutex cache_mutex;
HashMap<uint64_t, CachedBake *> cache;
uint64_t lookups = 0;
int baked = 0;
int baked_on_workers = 0;
int bakes_reused = 0;

} // namespace

Ref<HairCardBake> HairCardBake::bake(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_cards, int p_samples, float p_root_width, float p_tip_width) {
	const int sc = p_counts.size();
	const int samples = MAX(p_samples, 2);
	if (sc == 0 || p_cards <= 0) {
		return Ref<HairCardBake>();
	}
	const int k_count = MIN(p_cards, sc);

	// Every strand resampled: FEATURE_POINTS for the clustering, samples for the cards.
	LocalVector<Vector3> feat;
	feat.resize(sc * FEATURE_POINTS);
	LocalVector<Vector3> fine;
	fine.resize(sc * samples);
	{
		int start = 0;
		for (int s = 0; s < sc; s++) {
			const int n = MAX(p_counts[s], 0);
			resample(p_points.ptr() + start, n, FEATURE_POINTS, feat.ptr() + s * FEATURE_POINTS);
			resample(p_points.ptr() + start, n, samples, fine.ptr() + s * samples);
			start += n;
		}
	}
	// Wang et al. 2009's distance between strands: the mean squared distance of matching points.
	auto distance = [&](const Vector3 *p_a, const Vector3 *p_b) {
		float d = 0.0f;
		for (int i = 0; i < FEATURE_POINTS; i++) {
			d += p_a[i].distance_squared_to(p_b[i]);
		}
		return d * (1.0f / FEATURE_POINTS);
	};

	// k-means++ seeds (Arthur and Vassilvitskii 2007), then Lloyd's iterations.
	RandomPCG rng{ 0x5eedca7du };
	LocalVector<Vector3> centres;
	centres.resize(k_count * FEATURE_POINTS);
	LocalVector<float> nearest;
	nearest.resize(sc);
	{
		const int first = rng.rand() % (uint32_t)sc;
		for (int i = 0; i < FEATURE_POINTS; i++) {
			centres[i] = feat[first * FEATURE_POINTS + i];
		}
		double total = 0.0;
		for (int s = 0; s < sc; s++) {
			nearest[s] = distance(&feat[s * FEATURE_POINTS], &centres[0]);
			total += nearest[s];
		}
		for (int c = 1; c < k_count; c++) {
			double pick = rng.randf() * total;
			int chosen = sc - 1;
			for (int s = 0; s < sc; s++) {
				pick -= nearest[s];
				if (pick <= 0.0) {
					chosen = s;
					break;
				}
			}
			for (int i = 0; i < FEATURE_POINTS; i++) {
				centres[c * FEATURE_POINTS + i] = feat[chosen * FEATURE_POINTS + i];
			}
			total = 0.0;
			for (int s = 0; s < sc; s++) {
				nearest[s] = MIN(nearest[s], distance(&feat[s * FEATURE_POINTS], &centres[c * FEATURE_POINTS]));
				total += nearest[s];
			}
		}
	}
	LocalVector<int> label;
	label.resize(sc);
	LocalVector<int> next_label;
	next_label.resize(sc);
	// The assignment (strands x clumps distances) is most of the bake: spread over the worker threads.
	struct Assign {
		const Vector3 *feat;
		const Vector3 *centres;
		int *out;
		int k_count;
		void run(uint32_t p_strand, void *) {
			const Vector3 *a = feat + p_strand * FEATURE_POINTS;
			float best = 1e30f;
			int best_c = 0;
			for (int c = 0; c < k_count; c++) {
				const Vector3 *b = centres + c * FEATURE_POINTS;
				float d = 0.0f;
				for (int i = 0; i < FEATURE_POINTS; i++) {
					d += a[i].distance_squared_to(b[i]);
				}
				if (d < best) {
					best = d;
					best_c = c;
				}
			}
			out[p_strand] = best_c;
		}
	};
	for (int iter = 0; iter < 8; iter++) {
		Assign assign{ feat.ptr(), centres.ptr(), next_label.ptr(), k_count };
		WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_template_group_task(&assign, &Assign::run, (void *)nullptr, sc, -1, true, String("HairCardBake"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
		bool changed = false;
		for (int s = 0; s < sc; s++) {
			if (iter == 0 || label[s] != next_label[s]) {
				changed = true;
			}
			label[s] = next_label[s];
		}
		if (!changed) {
			break;
		}
		LocalVector<int> members;
		members.resize(k_count);
		for (int c = 0; c < k_count; c++) {
			members[c] = 0;
			for (int i = 0; i < FEATURE_POINTS; i++) {
				centres[c * FEATURE_POINTS + i] = Vector3();
			}
		}
		for (int s = 0; s < sc; s++) {
			members[label[s]]++;
			for (int i = 0; i < FEATURE_POINTS; i++) {
				centres[label[s] * FEATURE_POINTS + i] += feat[s * FEATURE_POINTS + i];
			}
		}
		for (int c = 0; c < k_count; c++) {
			if (members[c] == 0) {
				// An empty cluster takes a random strand.
				const int s = rng.rand() % (uint32_t)sc;
				for (int i = 0; i < FEATURE_POINTS; i++) {
					centres[c * FEATURE_POINTS + i] = feat[s * FEATURE_POINTS + i];
				}
				continue;
			}
			for (int i = 0; i < FEATURE_POINTS; i++) {
				centres[c * FEATURE_POINTS + i] /= float(members[c]);
			}
		}
	}

	LocalVector<LocalVector<int>> clusters;
	clusters.resize(k_count);
	for (int s = 0; s < sc; s++) {
		clusters[label[s]].push_back(s);
	}
	int cards = 0;
	for (int c = 0; c < k_count; c++) {
		cards += clusters[c].is_empty() ? 0 : 1;
	}

	Ref<HairCardBake> r;
	r.instantiate();
	r->card_count = cards;
	r->samples = samples;
	r->points.resize(cards * samples);
	r->strand_counts.resize(cards);
	r->strand_card.resize(sc);
	for (int a = 0; a < 2; a++) {
		r->axis[a].resize(cards * samples);
		r->half_width[a].resize(cards * samples);
	}

	LocalVector<Vector3> mean, tangent, frame_u, frame_v;
	mean.resize(samples);
	tangent.resize(samples);
	frame_u.resize(samples);
	frame_v.resize(samples);
	LocalVector<float> spread;
	int card = 0;
	for (int c = 0; c < k_count; c++) {
		const LocalVector<int> &list = clusters[c];
		if (list.is_empty()) {
			continue;
		}
		// The card's centre line: the clump's mean strand.
		for (int k = 0; k < samples; k++) {
			Vector3 m;
			for (const int s : list) {
				m += fine[s * samples + k];
			}
			mean[k] = m / float(list.size());
		}
		for (int k = 0; k < samples; k++) {
			Vector3 t = mean[MIN(k + 1, samples - 1)] - mean[MAX(k - 1, 0)];
			if (t.length_squared() < 1e-14f) {
				t = k > 0 ? tangent[k - 1] : Vector3(0, -1, 0);
			}
			tangent[k] = t.normalized();
		}
		// Rotation-minimising (Bishop) frames, carried along by parallel transport.
		frame_u[0] = any_perpendicular(tangent[0]);
		for (int k = 1; k < samples; k++) {
			Vector3 u = rotate_between(tangent[k - 1], tangent[k], frame_u[k - 1]);
			u = (u - tangent[k] * u.dot(tangent[k]));
			frame_u[k] = u.length_squared() > 1e-12f ? u.normalized() : any_perpendicular(tangent[k]);
		}
		for (int k = 0; k < samples; k++) {
			frame_v[k] = tangent[k].cross(frame_u[k]);
		}
		// The card's angle about its centre line: the one with the least spread of the strands out
		// of its plane (DiffHairCard's root orientation search), here in closed form: the principal
		// axis of the strands' offsets in the frames, summed along the card.
		double cuu = 0.0, cuv = 0.0, cvv = 0.0;
		for (const int s : list) {
			for (int k = 1; k < samples; k++) {
				const Vector3 o = fine[s * samples + k] - mean[k];
				const double ou = o.dot(frame_u[k]);
				const double ov = o.dot(frame_v[k]);
				cuu += ou * ou;
				cuv += ou * ov;
				cvv += ov * ov;
			}
		}
		const float angle = 0.5f * (float)Math::atan2(2.0 * cuv, cuu - cvv);
		const float ca = Math::cos(angle);
		const float sa = Math::sin(angle);
		for (int k = 0; k < samples; k++) {
			const int i = card * samples + k;
			r->points.write[i] = mean[k];
			const Vector3 b = frame_u[k] * ca + frame_v[k] * sa;
			r->axis[0].write[i] = b;
			r->axis[1].write[i] = tangent[k].cross(b);
		}
		// Half widths: the strands' offsets along each axis, 95th percentile (a flyaway does not
		// widen the card), at least the strand's own half width.
		for (int a = 0; a < 2; a++) {
			for (int k = 0; k < samples; k++) {
				const int i = card * samples + k;
				spread.clear();
				for (const int s : list) {
					spread.push_back(Math::abs((fine[s * samples + k] - mean[k]).dot(r->axis[a][i])));
				}
				spread.sort();
				const float w95 = spread[MIN((int)(0.95f * spread.size()), (int)spread.size() - 1)];
				const float own = 0.5f * Math::lerp(p_root_width, p_tip_width, float(k) / float(samples - 1));
				r->half_width[a].write[i] = MAX(w95 + own, 4.0f * own);
			}
		}
		r->strand_counts.set(card, list.size());
		for (const int s : list) {
			r->strand_card.set(s, card);
		}
		card++;
	}

	return r;
}

namespace {

// The bake of these strands, started if there is none. With the lock held.
CachedBake *find_or_start(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_cards, int p_samples, float p_root_width, float p_tip_width, bool p_on_worker) {
	const float widths[2] = { p_root_width, p_tip_width };
	const int sizes[2] = { p_cards, p_samples };
	uint64_t key = 0;
	for (uint32_t half = 0; half < 2; half++) {
		uint32_t h = hash_murmur3_buffer(p_points.ptr(), p_points.size() * sizeof(Vector3), 0x48414952 + half);
		h = hash_murmur3_buffer(p_counts.ptr(), p_counts.size() * sizeof(int32_t), h);
		h = hash_murmur3_buffer(widths, sizeof(widths), h);
		h = hash_murmur3_buffer(sizes, sizeof(sizes), h);
		key = (key << 32) | h;
	}

	lookups++;
	CachedBake *c = nullptr;
	if (CachedBake **found = cache.getptr(key)) {
		c = *found;
	} else {
		// Make room: the unused bake asked for longest ago goes first.
		uint32_t unused = 0;
		uint64_t oldest = 0;
		uint64_t oldest_used = UINT64_MAX;
		for (const KeyValue<uint64_t, CachedBake *> &E : cache) {
			CachedBake *b = E.value;
			if (b->task != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()->is_task_completed(b->task)) {
				WorkerThreadPool::get_singleton()->wait_for_task_completion(b->task); // Its node left before it was done.
				b->task = WorkerThreadPool::INVALID_TASK_ID;
			}
			if (b->task != WorkerThreadPool::INVALID_TASK_ID || (b->bake.is_valid() && b->bake->get_reference_count() > 1)) {
				continue;
			}
			unused++;
			if (b->used < oldest_used) {
				oldest_used = b->used;
				oldest = E.key;
			}
		}
		if (unused >= UNUSED_BAKES_KEPT) {
			memdelete(cache[oldest]);
			cache.erase(oldest);
		}
		c = memnew(CachedBake);
		cache[key] = c;
		BakeTask *t = memnew(BakeTask);
		t->points = p_points;
		t->counts = p_counts;
		t->cards = p_cards;
		t->samples = p_samples;
		t->root_width = p_root_width;
		t->tip_width = p_tip_width;
		t->into = c;
		baked++;
		if (!p_on_worker) {
			BakeTask::run(t);
		} else {
			baked_on_workers++;
			c->task = WorkerThreadPool::get_singleton()->add_native_task(&BakeTask::run, t, false, "HairCardBake");
		}
	}
	c->used = lookups;
	return c;
}

} // namespace

Ref<HairCardBake> HairCardBake::get_cached(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_cards, int p_samples, float p_root_width, float p_tip_width) {
	MutexLock lock(cache_mutex);
	CachedBake *c = find_or_start(p_points, p_counts, p_cards, p_samples, p_root_width, p_tip_width, false);
	if (c->task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(c->task);
		c->task = WorkerThreadPool::INVALID_TASK_ID;
	}
	bakes_reused += c->taken ? 1 : 0;
	c->taken = true;
	return c->bake;
}

bool HairCardBake::start(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_cards, int p_samples, float p_root_width, float p_tip_width) {
	MutexLock lock(cache_mutex);
	const CachedBake *c = find_or_start(p_points, p_counts, p_cards, p_samples, p_root_width, p_tip_width, true);
	return c->task == WorkerThreadPool::INVALID_TASK_ID || WorkerThreadPool::get_singleton()->is_task_completed(c->task);
}

void HairCardBake::get_counts(int &r_baked, int &r_on_workers, int &r_reused) {
	MutexLock lock(cache_mutex);
	r_baked = baked;
	r_on_workers = baked_on_workers;
	r_reused = bakes_reused;
}

void HairCardBake::clear_cache() {
	MutexLock lock(cache_mutex);
	for (const KeyValue<uint64_t, CachedBake *> &E : cache) {
		if (E.value->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(E.value->task);
		}
		memdelete(E.value);
	}
	cache.clear();
}
