/**************************************************************************/
/*  rt_cluster_cut.h                                                      */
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

#include <cstdint>

// The cut of a cluster LOD hierarchy over its streamed, resident groups (docs/ideas/geometry-streaming-pool.md), as
// Nanite cuts it: plain C++ so tools/cluster_cut_check.cpp replays it on dumped hierarchies.
//
// A hierarchy group (clodBuild's) may be split into several page groups (runs) to fit a page; it counts as resident
// only when all of them are, so it is swapped whole. Pages arrive parents first (a group's parents are the groups
// holding clusters simplified from it), so the resident groups always form a rooted subgraph, and this rule gives a
// crack-free cut: a cluster is traced when its own group is resident and too coarse to stand in for (its
// simplification error is past the threshold), and the group it was simplified from is fine enough or not resident.
// A cluster that stands in for a finer group it would rather trace asks for that group's page groups.
struct RTCutRow {
	uint32_t self_first = 0; // The cluster's own group's page groups, in the groups array.
	uint32_t self_count = 0;
	uint32_t refined_first = 0; // The group it was simplified from (none: original geometry).
	uint32_t refined_count = 0;
	uint32_t page_group = 0; // The page group holding the cluster.
};

// p_self_too_coarse(k): the own group's error is past the threshold (always at full detail). p_want(k): the refined
// group's error over the threshold (above 1: the finer group is wanted; any value for original geometry).
// p_resident(g), p_request(g, priority), p_touch(g) on page groups; p_emit(k) for each traced cluster, in row order.
template <typename SelfTooCoarse, typename Want, typename Resident, typename Request, typename Touch, typename Emit>
void rt_cluster_cut_resident(uint32_t p_count, const RTCutRow *p_rows, const uint32_t *p_groups, SelfTooCoarse p_self_too_coarse, Want p_want,
		Resident p_resident, Request p_request, Touch p_touch, Emit p_emit) {
	const auto all_resident = [&](uint32_t p_first, uint32_t p_n) -> bool {
		for (uint32_t i = 0; i < p_n; i++) {
			if (!p_resident(p_groups[p_first + i])) {
				return false;
			}
		}
		return p_n > 0;
	};
	uint32_t touched = UINT32_MAX; // A page group's clusters are consecutive rows: touch each once.
	for (uint32_t k = 0; k < p_count; k++) {
		const RTCutRow &row = p_rows[k];
		if (!all_resident(row.self_first, row.self_count) || !p_self_too_coarse(k)) {
			continue; // Not here, or a coarser stand-in is traced.
		}
		if (row.refined_count > 0) {
			const float want = p_want(k);
			if (want > 1.0f) {
				if (all_resident(row.refined_first, row.refined_count)) {
					continue; // The finer group is traced instead.
				}
				for (uint32_t i = 0; i < row.refined_count; i++) {
					const uint32_t g = p_groups[row.refined_first + i];
					if (!p_resident(g)) {
						p_request(g, want < 1e6f ? want : 1e6f);
					}
				}
			}
		}
		if (row.page_group != touched) {
			p_touch(row.page_group);
			touched = row.page_group;
		}
		p_emit(k);
	}
}
