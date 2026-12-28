/**************************************************************************/
/*  plant_parts.h                                                         */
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

// Plants built from instanced parts (docs/ideas/plant-assemblies.md; trees.md 9j; instanced-parts-grass-bamboo.md):
// the steps every generator shares. Repeated leafy sub-parts (a tree's shoots, a bamboo's twigs, a shrub's sprays)
// fall into bands of equal counts by what shapes them; a band's prototype is grown once by the plant's own rules, the
// best of a few growths against the band's laws; each site keeps its own frame and is placed as a record of its band's
// MultiMesh in the plant's space, which RenderingServer.mesh_set_parts (ArrayMesh.parts) draws under every instance.
// Unreal's Nanite Assemblies (5.7-5.9) and the GDC 2026 path-traced forest build foliage the same way.

#include "core/math/transform_3d.h"
#include "core/templates/local_vector.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"

namespace PlantParts {

// The edges splitting p_values into p_bands bands of equal counts (p_bands - 1 edges, at the quantiles).
LocalVector<float> quantile_edges(const LocalVector<float> &p_values, int p_bands);
// The band of p_value: the number of edges at or under it.
int band_of(float p_value, const LocalVector<float> &p_edges);

// Each site's prototype: its outer band (p_outer, 0..p_outer_count - 1, or -1 for none), then within that band one of
// p_inner_bands of equal counts by p_inner (a twig's length, say). Prototype = outer * p_inner_bands + inner; -1 for a
// site with no outer band.
LocalVector<int> nest_bands(const LocalVector<int> &p_outer, int p_outer_count, const LocalVector<float> &p_inner, int p_inner_bands);

// A prototype stands for hundreds or thousands of sites, so its own few random draws would set the whole band (a first
// tree build's crowns came out 8% short of leaf area): of up to p_attempts growths, the one nearest the band's laws.
// p_grow(attempt) grows one and returns its error (negative: nothing grown, skipped); p_keep() is called right after
// each growth better than all before it, so the caller keeps that growth. Stops once the error is under p_good.
// Returns the best error (INFINITY when nothing grew).
template <typename G, typename K>
float best_of(int p_attempts, float p_good, G &&p_grow, K &&p_keep) {
	float best = INFINITY;
	for (int attempt = 0; attempt < p_attempts && best > p_good; attempt++) {
		const float err = p_grow(attempt);
		if (err >= 0.0f && err < best) {
			best = err;
			p_keep();
		}
	}
	return best;
}

// Whether site p_site is kept, with chance p_keep: the same sites for the same seed and salt, whatever else changes.
bool kept(uint32_t p_site, uint32_t p_seed, uint32_t p_salt, float p_keep);

// Half of a part's records, the first ones (shuffled, so a fair sample), grown to keep their area (Cook et al. 2007): a far
// mesh made at its first thinned level.
void halve(LocalVector<Transform3D> &r_records);

// A part: p_mesh placed by p_records (the owner's space), with a custom value each when p_custom is given (as many as
// the records). Written as one buffer, so a headless server keeps it too (its per-record setters are dropped there) and
// the part saves and bakes from it. Traced as one merged structure that every owner of the part shares
// (RenderingServer.multimesh_set_rt_merged), not as a top-level entry per record of every owner; p_mesh is best left
// uncompressed, since the merge bakes from float positions. r_buffer, when given, receives the buffer.
Ref<MultiMesh> make_part(const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_records, const LocalVector<Color> *p_custom = nullptr, PackedFloat32Array *r_buffer = nullptr);

} // namespace PlantParts
