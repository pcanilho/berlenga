/**************************************************************************/
/*  geometry_page_builder.cpp                                             */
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

#include "geometry_page_builder.h"

#include "core/error/error_macros.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

namespace {

_FORCE_INLINE_ uint32_t align16(uint32_t p_value) {
	return (p_value + 15u) & ~15u;
}

struct PageTotals {
	uint32_t groups = 0;
	uint32_t clusters = 0;
	uint32_t vertices = 0;
	uint32_t index_bytes = 0;
};

uint32_t page_bytes(const GeometryPageBuilder::Input &p_input, const PageTotals &p_totals) {
	uint64_t size = align16(sizeof(GeometryPageBuilder::PageHeader) + p_totals.groups * sizeof(GeometryPageBuilder::PageGroup) + p_totals.clusters * sizeof(GeometryPageBuilder::PageCluster));
	for (const GeometryPageBuilder::Stream &stream : p_input.streams) {
		size += align16(p_totals.vertices * stream.stride);
	}
	size += align16(p_totals.index_bytes);
	return size > UINT32_MAX ? UINT32_MAX : uint32_t(size);
}

// A cluster's unique vertices in first-use order and its triangles as local indices.
bool localize_cluster(const GeometryPageBuilder::Input &p_input, uint32_t p_cluster, LocalVector<uint32_t> &r_vertices, LocalVector<uint8_t> &r_indices) {
	r_vertices.clear();
	r_indices.clear();
	const uint32_t first = p_input.cluster_first_index[p_cluster];
	const uint32_t count = p_input.cluster_index_count[p_cluster];
	if (count % 3 != 0 || count / 3 > GeometryPageBuilder::MAX_CLUSTER_TRIANGLES) {
		return false;
	}
	HashMap<uint32_t, uint32_t> local;
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t v = p_input.indices[first + i];
		if (v >= p_input.vertex_count) {
			return false;
		}
		HashMap<uint32_t, uint32_t>::Iterator it = local.find(v);
		uint32_t l;
		if (it) {
			l = it->value;
		} else {
			l = r_vertices.size();
			if (l >= GeometryPageBuilder::MAX_CLUSTER_VERTICES) {
				return false;
			}
			local.insert(v, l);
			r_vertices.push_back(v);
		}
		r_indices.push_back(uint8_t(l));
	}
	return true;
}

struct PendingPage {
	PageTotals totals;
	LocalVector<uint32_t> groups; // Input group indices.
};

Vector<uint8_t> write_page(const GeometryPageBuilder::Input &p_input, const PendingPage &p_page) {
	using B = GeometryPageBuilder;
	Vector<uint8_t> bytes;
	const uint32_t size = page_bytes(p_input, p_page.totals);
	bytes.resize(size);
	uint8_t *w = bytes.ptrw();
	memset(w, 0, size);

	B::PageHeader header;
	header.group_count = p_page.totals.groups;
	header.cluster_count = p_page.totals.clusters;
	header.vertex_count = p_page.totals.vertices;
	header.stream_count = p_input.streams.size();
	header.groups_offset = sizeof(B::PageHeader);
	header.clusters_offset = header.groups_offset + header.group_count * sizeof(B::PageGroup);
	uint32_t offset = align16(header.clusters_offset + header.cluster_count * sizeof(B::PageCluster));
	for (uint32_t s = 0; s < p_input.streams.size(); s++) {
		header.stream_offsets[s] = offset;
		header.stream_strides[s] = p_input.streams[s].stride;
		offset += align16(header.vertex_count * p_input.streams[s].stride);
	}
	header.indices_offset = offset;
	header.size = size;
	memcpy(w, &header, sizeof(header));

	B::PageGroup *groups = reinterpret_cast<B::PageGroup *>(w + header.groups_offset);
	B::PageCluster *clusters = reinterpret_cast<B::PageCluster *>(w + header.clusters_offset);
	uint32_t cluster_at = 0;
	uint32_t vertex_at = 0;
	uint32_t index_at = header.indices_offset;
	LocalVector<uint32_t> local_vertices;
	LocalVector<uint8_t> local_indices;
	for (uint32_t gi = 0; gi < p_page.groups.size(); gi++) {
		const uint32_t g = p_page.groups[gi];
		groups[gi].group = g;
		groups[gi].first_cluster = cluster_at;
		groups[gi].cluster_count = p_input.group_cluster_count[g];
		for (uint32_t c = 0; c < p_input.group_cluster_count[g]; c++) {
			const uint32_t cluster = p_input.group_first_cluster[g] + c;
			localize_cluster(p_input, cluster, local_vertices, local_indices); // Checked by group_bytes().
			B::PageCluster &pc = clusters[cluster_at++];
			pc.source_cluster = cluster;
			pc.first_vertex = vertex_at;
			pc.index_offset = index_at;
			pc.vertex_count = uint16_t(local_vertices.size());
			pc.triangle_count = uint16_t(local_indices.size() / 3);
			const uint32_t position_first = p_input.cluster_position_first.is_empty() ? B::Input::INVALID_POSITIONS : p_input.cluster_position_first[cluster];
			for (uint32_t s = 0; s < p_input.streams.size(); s++) {
				const B::Stream &stream = p_input.streams[s];
				uint8_t *dst = w + header.stream_offsets[s] + uint64_t(vertex_at) * stream.stride;
				if (s == p_input.position_stream && position_first != B::Input::INVALID_POSITIONS) {
					memcpy(dst, p_input.override_positions + uint64_t(position_first) * 3, local_vertices.size() * 12); // Checked by build().
					continue;
				}
				for (uint32_t v = 0; v < local_vertices.size(); v++) {
					memcpy(dst + v * stream.stride, stream.data + uint64_t(local_vertices[v]) * stream.stride, stream.stride);
				}
			}
			memcpy(w + index_at, local_indices.ptr(), local_indices.size());
			index_at += local_indices.size();
			vertex_at += local_vertices.size();
		}
	}
	return bytes;
}

} // namespace

uint32_t GeometryPageBuilder::group_bytes(const Input &p_input, uint32_t p_group) {
	PageTotals totals;
	totals.groups = 1;
	LocalVector<uint32_t> local_vertices;
	LocalVector<uint8_t> local_indices;
	for (uint32_t c = 0; c < p_input.group_cluster_count[p_group]; c++) {
		if (!localize_cluster(p_input, p_input.group_first_cluster[p_group] + c, local_vertices, local_indices)) {
			return 0;
		}
		totals.clusters++;
		totals.vertices += local_vertices.size();
		totals.index_bytes += local_indices.size();
	}
	return page_bytes(p_input, totals);
}

Error GeometryPageBuilder::build(const Input &p_input, Output &r_output) {
	const uint32_t group_count = p_input.group_first_cluster.size();
	ERR_FAIL_COND_V(p_input.streams.is_empty() || p_input.streams.size() > MAX_STREAMS, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_input.group_cluster_count.size() != group_count, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_input.group_parent_offsets.size() != group_count + 1, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_input.cluster_first_index.size() != p_input.cluster_index_count.size(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_input.page_size < 4096 || p_input.page_size % 16 != 0, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!p_input.cluster_position_first.is_empty() && (p_input.cluster_position_first.size() != p_input.cluster_first_index.size() ||
			p_input.position_stream >= p_input.streams.size() || p_input.streams[p_input.position_stream].stride != 12 || p_input.override_positions == nullptr), ERR_INVALID_PARAMETER);

	r_output = Output();
	r_output.group_page.resize(group_count);
	r_output.group_is_root.resize(group_count);

	PendingPage root;
	PendingPage streamed;
	LocalVector<uint32_t> local_vertices;
	LocalVector<uint8_t> local_indices;

	auto flush = [&](PendingPage &r_page, bool p_root) {
		if (r_page.groups.is_empty()) {
			return;
		}
		LocalVector<Vector<uint8_t>> &list = p_root ? r_output.root_pages : r_output.pages;
		list.push_back(write_page(p_input, r_page));
		r_page = PendingPage();
	};

	for (uint32_t g = 0; g < group_count; g++) {
		ERR_FAIL_COND_V(p_input.group_first_cluster[g] + p_input.group_cluster_count[g] > p_input.cluster_first_index.size(), ERR_INVALID_PARAMETER);
		const bool is_root = p_input.group_parent_offsets[g] == p_input.group_parent_offsets[g + 1];
		PageTotals add;
		add.groups = 1;
		for (uint32_t c = 0; c < p_input.group_cluster_count[g]; c++) {
			ERR_FAIL_COND_V_MSG(!localize_cluster(p_input, p_input.group_first_cluster[g] + c, local_vertices, local_indices), ERR_INVALID_DATA,
					vformat("Cluster %d breaks the page limits (%d vertices, %d triangles) or indexes past the vertices.", p_input.group_first_cluster[g] + c, MAX_CLUSTER_VERTICES, MAX_CLUSTER_TRIANGLES));
			if (!p_input.cluster_position_first.is_empty()) {
				const uint32_t first = p_input.cluster_position_first[p_input.group_first_cluster[g] + c];
				ERR_FAIL_COND_V_MSG(first != Input::INVALID_POSITIONS && uint64_t(first) + local_vertices.size() > p_input.override_position_count, ERR_INVALID_DATA,
						vformat("Cluster %d's own positions run past override_positions.", p_input.group_first_cluster[g] + c));
			}
			add.clusters++;
			add.vertices += local_vertices.size();
			add.index_bytes += local_indices.size();
		}
		ERR_FAIL_COND_V_MSG(page_bytes(p_input, add) > p_input.page_size, ERR_INVALID_DATA,
				vformat("Group %d needs %d bytes, more than a %d-byte page: cap the hierarchy's group size.", g, page_bytes(p_input, add), p_input.page_size));

		PendingPage &page = is_root ? root : streamed;
		PageTotals sum = page.totals;
		sum.groups += add.groups;
		sum.clusters += add.clusters;
		sum.vertices += add.vertices;
		sum.index_bytes += add.index_bytes;
		if (page_bytes(p_input, sum) > p_input.page_size) {
			flush(page, is_root);
			sum = add;
		}
		page.totals = sum;
		page.groups.push_back(g);
		r_output.group_is_root[g] = is_root ? 1 : 0;
		r_output.group_page[g] = (is_root ? r_output.root_pages.size() : r_output.pages.size()); // The pending page's index.
	}
	flush(root, true);
	flush(streamed, false);

	// Page dependencies: a streamed page needs the streamed pages of its groups' parents; parents in root pages are
	// always resident. Coarse-to-fine packing puts a parent's page at or before its child's.
	r_output.page_parent_offsets.resize(r_output.pages.size() + 1);
	LocalVector<LocalVector<uint32_t>> parents_of;
	parents_of.resize(r_output.pages.size());
	for (uint32_t g = 0; g < group_count; g++) {
		if (r_output.group_is_root[g]) {
			continue;
		}
		const uint32_t page = r_output.group_page[g];
		for (uint32_t j = p_input.group_parent_offsets[g]; j < p_input.group_parent_offsets[g + 1]; j++) {
			const uint32_t parent = p_input.group_parents[j];
			ERR_FAIL_UNSIGNED_INDEX_V(parent, group_count, ERR_INVALID_DATA);
			if (r_output.group_is_root[parent]) {
				continue;
			}
			const uint32_t parent_page = r_output.group_page[parent];
			if (parent_page == page) {
				continue;
			}
			ERR_FAIL_COND_V_MSG(parent_page > page, ERR_INVALID_DATA, vformat("Group %d is packed before its parent %d: order groups coarse to fine.", g, parent));
			if (!parents_of[page].has(parent_page)) {
				parents_of[page].push_back(parent_page);
			}
		}
	}
	for (uint32_t p = 0; p < r_output.pages.size(); p++) {
		r_output.page_parent_offsets[p] = r_output.page_parents.size();
		for (uint32_t parent : parents_of[p]) {
			r_output.page_parents.push_back(parent);
		}
	}
	r_output.page_parent_offsets[r_output.pages.size()] = r_output.page_parents.size();
	return OK;
}

bool GeometryPageBuilder::read_cluster(const uint8_t *p_page, uint32_t p_page_size, uint32_t p_cluster, LocalVector<uint32_t> &r_page_vertex_indices) {
	r_page_vertex_indices.clear();
	ERR_FAIL_COND_V(p_page_size < sizeof(PageHeader), false);
	PageHeader header;
	memcpy(&header, p_page, sizeof(header));
	ERR_FAIL_COND_V(header.magic != MAGIC || header.version != VERSION || header.size > p_page_size, false);
	ERR_FAIL_UNSIGNED_INDEX_V(p_cluster, header.cluster_count, false);
	PageCluster cluster;
	memcpy(&cluster, p_page + header.clusters_offset + p_cluster * sizeof(PageCluster), sizeof(cluster));
	ERR_FAIL_COND_V(cluster.index_offset + cluster.triangle_count * 3u > header.size, false);
	for (uint32_t i = 0; i < cluster.triangle_count * 3u; i++) {
		const uint8_t local = p_page[cluster.index_offset + i];
		ERR_FAIL_COND_V(local >= cluster.vertex_count, false);
		r_page_vertex_indices.push_back(cluster.first_vertex + local);
	}
	return true;
}
