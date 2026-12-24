/**************************************************************************/
/*  plant_parts.cpp                                                       */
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

#include "plant_parts.h"

#include "core/templates/hashfuncs.h"
#include "servers/rendering/rendering_server.h"

namespace PlantParts {

LocalVector<float> quantile_edges(const LocalVector<float> &p_values, int p_bands) {
	LocalVector<float> edges;
	const int n = int(p_values.size());
	if (n == 0 || p_bands < 2) {
		return edges;
	}
	LocalVector<float> sorted;
	sorted = p_values;
	sorted.sort();
	edges.resize(p_bands - 1);
	for (int e = 0; e < p_bands - 1; e++) {
		edges[e] = sorted[MIN(n - 1, n * (e + 1) / p_bands)];
	}
	return edges;
}

int band_of(float p_value, const LocalVector<float> &p_edges) {
	int b = 0;
	while (b < int(p_edges.size()) && p_value >= p_edges[b]) {
		b++;
	}
	return b;
}

LocalVector<int> nest_bands(const LocalVector<int> &p_outer, int p_outer_count, const LocalVector<float> &p_inner, int p_inner_bands) {
	const int n = int(p_outer.size());
	LocalVector<int> proto;
	proto.resize(n);
	LocalVector<LocalVector<float>> inner;
	inner.resize(MAX(p_outer_count, 0));
	for (int k = 0; k < n; k++) {
		proto[k] = -1;
		if (p_outer[k] >= 0 && p_outer[k] < p_outer_count) {
			inner[p_outer[k]].push_back(p_inner[k]);
		}
	}
	LocalVector<LocalVector<float>> edges;
	edges.resize(inner.size());
	for (uint32_t b = 0; b < inner.size(); b++) {
		edges[b] = quantile_edges(inner[b], p_inner_bands);
	}
	for (int k = 0; k < n; k++) {
		const int b = p_outer[k];
		if (b >= 0 && b < p_outer_count) {
			proto[k] = b * p_inner_bands + band_of(p_inner[k], edges[b]);
		}
	}
	return proto;
}

bool kept(uint32_t p_site, uint32_t p_seed, uint32_t p_salt, float p_keep) {
	if (p_keep >= 1.0f) {
		return true;
	}
	const uint32_t h = hash_murmur3_one_32(p_site * 2654435761u, p_seed ^ p_salt);
	return float(h & 0xffffu) / 65535.0f <= p_keep;
}

void halve(LocalVector<Transform3D> &r_records) {
	r_records.resize((r_records.size() + 1) / 2);
	const float grow = float(Math::SQRT2);
	for (Transform3D &t : r_records) {
		t.basis = t.basis.scaled_local(Vector3(grow, grow, grow));
	}
}

Ref<MultiMesh> make_part(const Ref<Mesh> &p_mesh, const LocalVector<Transform3D> &p_records, const LocalVector<Color> *p_custom, PackedFloat32Array *r_buffer) {
	Ref<MultiMesh> mm;
	if (p_mesh.is_null() || p_records.is_empty()) {
		return mm;
	}
	const bool custom = p_custom && p_custom->size() == p_records.size();
	mm.instantiate();
	mm->set_transform_format(MultiMesh::TRANSFORM_3D);
	mm->set_use_custom_data(custom);
	mm->set_mesh(p_mesh);
	mm->set_instance_count(int(p_records.size()));
	// MultiMesh's 3D layout: the basis rows, each with its origin component, then the custom colour.
	const int stride = custom ? 16 : 12;
	PackedFloat32Array buf;
	buf.resize(int(p_records.size()) * stride);
	float *w = buf.ptrw();
	for (uint32_t r = 0; r < p_records.size(); r++) {
		const Transform3D &t = p_records[r];
		float *o = w + r * stride;
		for (int row = 0; row < 3; row++) {
			o[row * 4 + 0] = t.basis.rows[row].x;
			o[row * 4 + 1] = t.basis.rows[row].y;
			o[row * 4 + 2] = t.basis.rows[row].z;
			o[row * 4 + 3] = t.origin[row];
		}
		if (custom) {
			const Color &c = (*p_custom)[r];
			o[12] = c.r;
			o[13] = c.g;
			o[14] = c.b;
			o[15] = c.a;
		}
	}
	RS::get_singleton()->multimesh_set_buffer(mm->get_rid(), buf);
	mm->set_rt_merged(true); // A property, so it survives the world cache.
	if (r_buffer) {
		*r_buffer = buf;
	}
	return mm;
}

} // namespace PlantParts
