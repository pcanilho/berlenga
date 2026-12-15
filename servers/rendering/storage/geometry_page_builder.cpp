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
#include "core/math/math_funcs.h"
#include "core/math/vector3.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

#include <cfloat>

namespace {

// Bounds of one cluster from the positions as the page stores them (float3), so culling matches what is drawn. The
// meshoptimizer meshopt_computeClusterBounds scheme (Kapoulkine), done here because servers link before modules: a
// sphere round every vertex (Ritter's two passes, then grown to hold the rest), a normal cone round the triangle
// normals' mean, its axis as snorm8 and the cutoff widened by the quantization so the facing test stays conservative.
// A cone wider than about 84 degrees (mean dot under 0.1) is not stored: such clusters face every way.
void cluster_bounds(const uint8_t *p_positions, bool p_float3, uint32_t p_vertex_count, const LocalVector<uint8_t> &p_indices, GeometryPageBuilder::PageCluster &r_cluster) {
	if (!p_float3 || p_vertex_count == 0) {
		return; // No bounds: never culled.
	}
	LocalVector<Vector3> p;
	p.resize(p_vertex_count);
	for (uint32_t v = 0; v < p_vertex_count; v++) {
		float f[3];
		memcpy(f, p_positions + v * 12, 12);
		p[v] = Vector3(f[0], f[1], f[2]);
	}
	// Ritter: the farthest point from vertex 0, then the farthest from it; grow for anything outside.
	uint32_t a = 0;
	for (uint32_t v = 1; v < p_vertex_count; v++) {
		if (p[v].distance_squared_to(p[0]) > p[a].distance_squared_to(p[0])) {
			a = v;
		}
	}
	uint32_t b = a;
	for (uint32_t v = 0; v < p_vertex_count; v++) {
		if (p[v].distance_squared_to(p[a]) > p[b].distance_squared_to(p[a])) {
			b = v;
		}
	}
	Vector3 center = (p[a] + p[b]) * 0.5;
	real_t radius = p[a].distance_to(p[b]) * 0.5;
	for (uint32_t v = 0; v < p_vertex_count; v++) {
		const real_t d = p[v].distance_to(center);
		if (d > radius) {
			const real_t grown = (radius + d) * 0.5;
			center += (p[v] - center) * ((d - grown) / d);
			radius = grown;
		}
	}
	// Float rounding: every vertex stays inside.
	for (uint32_t v = 0; v < p_vertex_count; v++) {
		radius = MAX(radius, p[v].distance_to(center));
	}
	r_cluster.center[0] = float(center.x);
	r_cluster.center[1] = float(center.y);
	r_cluster.center[2] = float(center.z);
	r_cluster.radius = float(radius) * (1.0f + 1e-6f) + 1e-7f;

	LocalVector<Vector3> normals;
	Vector3 sum;
	for (uint32_t i = 0; i + 2 < p_indices.size(); i += 3) {
		const Vector3 n = (p[p_indices[i + 1]] - p[p_indices[i]]).cross(p[p_indices[i + 2]] - p[p_indices[i]]);
		const real_t len = n.length();
		if (len > 0) {
			normals.push_back(n / len);
			sum += n / len;
		}
	}
	r_cluster.cone_cutoff = 127;
	if (normals.is_empty() || sum.length() == 0) {
		return;
	}
	Vector3 axis = sum.normalized();
	int8_t q[3];
	for (int k = 0; k < 3; k++) {
		q[k] = int8_t(CLAMP(Math::round(axis[k] * 127.0), -127.0, 127.0));
	}
	// The cone round the axis the shader reads back.
	const Vector3 qaxis = Vector3(q[0], q[1], q[2]).normalized();
	if (qaxis == Vector3()) {
		return;
	}
	real_t min_dot = 1;
	for (const Vector3 &n : normals) {
		min_dot = MIN(min_dot, n.dot(qaxis));
	}
	if (min_dot <= 0.1) {
		return;
	}
	const real_t cutoff = Math::sqrt(1 - min_dot * min_dot);
	const int cutoff_q = int(Math::ceil(cutoff * 127.0)) + 1;
	if (cutoff_q >= 127) {
		return;
	}
	for (int k = 0; k < 3; k++) {
		r_cluster.cone_axis[k] = q[k];
	}
	r_cluster.cone_cutoff = int8_t(cutoff_q);
}

_FORCE_INLINE_ uint32_t align16(uint32_t p_value) {
	return (p_value + 15u) & ~15u;
}

struct PageTotals {
	uint32_t groups = 0;
	uint32_t clusters = 0;
	uint32_t vertices = 0;
	uint32_t index_bytes = 0;
	uint32_t position_bytes = 0; // Quantized: the clusters' position blocks.
};

// Quantized positions (see the header): the surface's grid.
struct Quant {
	bool on = false;
	int32_t precision = 0;
};

uint32_t page_bytes(const GeometryPageBuilder::Input &p_input, const PageTotals &p_totals, const Quant &p_quant = Quant()) {
	uint64_t size = align16(sizeof(GeometryPageBuilder::PageHeader) + p_totals.groups * sizeof(GeometryPageBuilder::PageGroup) + p_totals.clusters * sizeof(GeometryPageBuilder::PageCluster));
	for (uint32_t s = 0; s < p_input.streams.size(); s++) {
		if (p_quant.on && s == p_input.position_stream) {
			size += align16(p_totals.clusters * 4 + p_totals.position_bytes);
			continue;
		}
		size += align16(p_totals.vertices * p_input.streams[s].stride);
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
	if (count == 0 || count % 3 != 0 || count / 3 > GeometryPageBuilder::MAX_CLUSTER_TRIANGLES) { // Counts are stored minus one.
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

// A cluster's positions as the float3 stream (or its own dilated positions) holds them, in local vertex order.
void cluster_positions(const GeometryPageBuilder::Input &p_input, uint32_t p_cluster, const LocalVector<uint32_t> &p_vertices, LocalVector<float> &r_xyz) {
	using B = GeometryPageBuilder;
	r_xyz.resize(p_vertices.size() * 3);
	const uint32_t position_first = p_input.cluster_position_first.is_empty() ? B::Input::INVALID_POSITIONS : p_input.cluster_position_first[p_cluster];
	if (position_first != B::Input::INVALID_POSITIONS) {
		memcpy(r_xyz.ptr(), p_input.override_positions + uint64_t(position_first) * 3, p_vertices.size() * 12);
		return;
	}
	const B::Stream &stream = p_input.streams[p_input.position_stream];
	for (uint32_t v = 0; v < p_vertices.size(); v++) {
		memcpy(r_xyz.ptr() + v * 3, stream.data + uint64_t(p_vertices[v]) * stream.stride, 12);
	}
}

_FORCE_INLINE_ int64_t grid_value(float p_value, int32_t p_precision) {
	return int64_t(Math::round(double(p_value) * Math::pow(2.0, double(p_precision))));
}

_FORCE_INLINE_ uint32_t bits_for(int64_t p_range) {
	uint32_t bits = 0;
	while (bits < 63 && (int64_t(1) << bits) <= p_range) {
		bits++;
	}
	return bits;
}

// A cluster's block: int32 min[3], uint32 widths, the packed offsets, one spare word.
uint32_t quantized_block(const LocalVector<float> &p_xyz, int32_t p_precision, LocalVector<uint32_t> *r_words) {
	const uint32_t n = p_xyz.size() / 3;
	int64_t lo[3] = { INT64_MAX, INT64_MAX, INT64_MAX };
	int64_t hi[3] = { INT64_MIN, INT64_MIN, INT64_MIN };
	for (uint32_t v = 0; v < n; v++) {
		for (int k = 0; k < 3; k++) {
			const int64_t q = grid_value(p_xyz[v * 3 + k], p_precision);
			lo[k] = MIN(lo[k], q);
			hi[k] = MAX(hi[k], q);
		}
	}
	uint32_t bits[3];
	for (int k = 0; k < 3; k++) {
		bits[k] = n > 0 ? bits_for(hi[k] - lo[k]) : 0;
	}
	const uint32_t per_vertex = bits[0] + bits[1] + bits[2];
	const uint32_t data_words = (n * per_vertex + 31) / 32 + 1;
	if (r_words) {
		r_words->resize(4 + data_words);
		memset(r_words->ptr(), 0, r_words->size() * 4);
		for (int k = 0; k < 3; k++) {
			(*r_words)[k] = uint32_t(int32_t(n > 0 ? lo[k] : 0));
		}
		(*r_words)[3] = bits[0] | (bits[1] << 5) | (bits[2] << 10);
		uint64_t at = 0;
		for (uint32_t v = 0; v < n; v++) {
			for (int k = 0; k < 3; k++) {
				const uint64_t value = uint64_t(grid_value(p_xyz[v * 3 + k], p_precision) - lo[k]);
				for (uint32_t b = 0; b < bits[k]; b++, at++) {
					if ((value >> b) & 1u) {
						(*r_words)[4 + (at >> 5)] |= 1u << (at & 31u);
					}
				}
			}
		}
	}
	return 16 + data_words * 4;
}

struct PendingPage {
	PageTotals totals;
	LocalVector<uint32_t> groups; // Input group indices.
};

Vector<uint8_t> write_page(const GeometryPageBuilder::Input &p_input, const PendingPage &p_page, const Quant &p_quant) {
	using B = GeometryPageBuilder;
	Vector<uint8_t> bytes;
	const uint32_t size = page_bytes(p_input, p_page.totals, p_quant);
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
		if (p_quant.on && s == p_input.position_stream) {
			header.stream_strides[s] = 0;
			offset += align16(header.cluster_count * 4 + p_page.totals.position_bytes);
			continue;
		}
		header.stream_strides[s] = p_input.streams[s].stride;
		offset += align16(header.vertex_count * p_input.streams[s].stride);
	}
	header.indices_offset = offset;
	header.size = size;
	header.quantized = p_quant.on ? 1 : 0;
	header.position_precision = p_quant.on ? p_quant.precision : 0;
	uint32_t block_at = p_quant.on ? header.stream_offsets[p_input.position_stream] + header.cluster_count * 4 : 0;
	LocalVector<float> xyz;
	LocalVector<float> decoded;
	LocalVector<uint32_t> block;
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
			pc.first_vertex = uint16_t(vertex_at); // Checked by group_bytes(): a page holds far fewer than 65536 vertices.
			pc.index_offset = index_at;
			pc.vertex_count_minus_one = uint8_t(local_vertices.size() - 1);
			pc.triangle_count_minus_one = uint8_t(local_indices.size() / 3 - 1);
			const uint32_t position_first = p_input.cluster_position_first.is_empty() ? B::Input::INVALID_POSITIONS : p_input.cluster_position_first[cluster];
			for (uint32_t s = 0; s < p_input.streams.size(); s++) {
				const B::Stream &stream = p_input.streams[s];
				if (p_quant.on && s == p_input.position_stream) {
					cluster_positions(p_input, cluster, local_vertices, xyz);
					quantized_block(xyz, p_quant.precision, &block);
					const uint32_t table = header.stream_offsets[s] + (cluster_at - 1) * 4;
					memcpy(w + table, &block_at, 4);
					memcpy(w + block_at, block.ptr(), block.size() * 4);
					block_at += block.size() * 4;
					continue;
				}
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
			if (p_quant.on) {
				// Bounds of the positions as they read back, so culling holds what is drawn.
				B::read_quantized_positions(w, size, cluster_at - 1, decoded);
				cluster_bounds(reinterpret_cast<const uint8_t *>(decoded.ptr()), true, local_vertices.size(), local_indices, pc);
			} else {
				cluster_bounds(w + header.stream_offsets[p_input.position_stream] + uint64_t(vertex_at) * 12, p_input.streams[p_input.position_stream].stride == 12, local_vertices.size(), local_indices, pc);
			}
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
	// Page vertex indices are 16-bit (PageCluster::first_vertex); a vertex takes at least 4 bytes per stream.
	ERR_FAIL_COND_V(p_input.page_size < 4096 || p_input.page_size % 16 != 0 || p_input.page_size > 65536 * 4, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!p_input.cluster_position_first.is_empty() && (p_input.cluster_position_first.size() != p_input.cluster_first_index.size() ||
			p_input.position_stream >= p_input.streams.size() || p_input.streams[p_input.position_stream].stride != 12 || p_input.override_positions == nullptr), ERR_INVALID_PARAMETER);

	r_output = Output();
	r_output.group_page.resize(group_count);
	r_output.group_is_root.resize(group_count);

	// Quantized positions: one grid for the whole surface, so a vertex two clusters share snaps the same in both
	// (no cracks; Nanite, Kuth et al. 2024).
	Quant quant;
	if (p_input.quantize_positions) {
		ERR_FAIL_COND_V(p_input.position_stream >= p_input.streams.size() || p_input.streams[p_input.position_stream].stride != 12, ERR_INVALID_PARAMETER);
		LocalVector<uint32_t> verts;
		LocalVector<uint8_t> tris;
		LocalVector<float> xyz;
		double log_sum = 0.0;
		uint32_t log_count = 0;
		float max_abs = 0.0f;
		const uint32_t cluster_count = p_input.cluster_first_index.size();
		LocalVector<float> extents; // Per cluster, the largest axis range.
		extents.resize(cluster_count);
		for (uint32_t c = 0; c < cluster_count; c++) {
			extents[c] = 0.0f;
			if (!localize_cluster(p_input, c, verts, tris)) {
				continue; // Refused below with its message.
			}
			cluster_positions(p_input, c, verts, xyz);
			float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
			float hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
			for (uint32_t i = 0; i < xyz.size(); i++) {
				lo[i % 3] = MIN(lo[i % 3], xyz[i]);
				hi[i % 3] = MAX(hi[i % 3], xyz[i]);
				max_abs = MAX(max_abs, Math::abs(xyz[i]));
			}
			const float extent = MAX(hi[0] - lo[0], MAX(hi[1] - lo[1], hi[2] - lo[2]));
			extents[c] = extent;
			if (extent > 0.0f) {
				log_sum += Math::log(double(extent)) / Math::log(2.0);
				log_count++;
			}
		}
		// Nanite's automatic precision (a step about 1/128 of a cluster), never coarser than the minimum.
		int32_t precision = p_input.min_position_precision;
		if (log_count > 0) {
			precision = MAX(precision, 7 - int32_t(Math::round(log_sum / log_count)));
		}
		// Grid values under 2^24 (exact float products everywhere) and cluster ranges within the bit budget.
		while (precision > -20) {
			bool fits = double(max_abs) * Math::pow(2.0, double(precision)) < double(1 << 24) - 1.0;
			for (uint32_t c = 0; fits && c < cluster_count; c++) {
				fits = double(extents[c]) * Math::pow(2.0, double(precision)) + 1.0 < double(1u << QUANTIZED_MAX_BITS);
			}
			if (fits) {
				break;
			}
			precision--;
		}
		quant.on = true;
		quant.precision = precision;
		r_output.quantized = true;
		r_output.position_precision = precision;
	}

	PendingPage root;
	PendingPage streamed;
	LocalVector<uint32_t> local_vertices;
	LocalVector<uint8_t> local_indices;
	LocalVector<float> quant_xyz;

	auto flush = [&](PendingPage &r_page, bool p_root) {
		if (r_page.groups.is_empty()) {
			return;
		}
		LocalVector<Vector<uint8_t>> &list = p_root ? r_output.root_pages : r_output.pages;
		list.push_back(write_page(p_input, r_page, quant));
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
			if (quant.on) {
				cluster_positions(p_input, p_input.group_first_cluster[g] + c, local_vertices, quant_xyz);
				add.position_bytes += quantized_block(quant_xyz, quant.precision, nullptr);
			}
		}
		ERR_FAIL_COND_V_MSG(page_bytes(p_input, add, quant) > p_input.page_size, ERR_INVALID_DATA,
				vformat("Group %d needs %d bytes, more than a %d-byte page: cap the hierarchy's group size.", g, page_bytes(p_input, add, quant), p_input.page_size));

		PendingPage &page = is_root ? root : streamed;
		PageTotals sum = page.totals;
		sum.groups += add.groups;
		sum.clusters += add.clusters;
		sum.vertices += add.vertices;
		sum.index_bytes += add.index_bytes;
		sum.position_bytes += add.position_bytes;
		if (page_bytes(p_input, sum, quant) > p_input.page_size) {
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
	ERR_FAIL_COND_V(cluster.index_offset + cluster.triangle_count() * 3u > header.size, false);
	for (uint32_t i = 0; i < cluster.triangle_count() * 3u; i++) {
		const uint8_t local = p_page[cluster.index_offset + i];
		ERR_FAIL_COND_V(local >= cluster.vertex_count(), false);
		r_page_vertex_indices.push_back(cluster.first_vertex + local);
	}
	return true;
}

bool GeometryPageBuilder::read_quantized_positions(const uint8_t *p_page, uint32_t p_page_size, uint32_t p_cluster, LocalVector<float> &r_xyz) {
	r_xyz.clear();
	ERR_FAIL_COND_V(p_page_size < sizeof(PageHeader), false);
	PageHeader header;
	memcpy(&header, p_page, sizeof(header));
	ERR_FAIL_COND_V(header.quantized != 1 || p_cluster >= header.cluster_count, false);
	uint32_t s = 0;
	while (s < header.stream_count && header.stream_strides[s] != 0) {
		s++;
	}
	ERR_FAIL_COND_V(s >= header.stream_count, false);
	PageCluster cluster;
	memcpy(&cluster, p_page + header.clusters_offset + p_cluster * sizeof(PageCluster), sizeof(cluster));
	uint32_t block = 0;
	memcpy(&block, p_page + header.stream_offsets[s] + p_cluster * 4, 4);
	ERR_FAIL_COND_V(block % 4 != 0 || uint64_t(block) + 20 > header.size || header.size > p_page_size, false);
	const uint32_t *w = reinterpret_cast<const uint32_t *>(p_page + block);
	const uint32_t bits[3] = { w[3] & 31u, (w[3] >> 5) & 31u, (w[3] >> 10) & 31u };
	const uint32_t per_vertex = bits[0] + bits[1] + bits[2];
	const uint32_t n = cluster.vertex_count();
	ERR_FAIL_COND_V(uint64_t(block) + 16 + ((uint64_t(n) * per_vertex + 31) / 32 + 1) * 4 > header.size, false);
	const float step = float(Math::pow(2.0, -double(header.position_precision)));
	r_xyz.resize(n * 3);
	uint32_t at = 0;
	for (uint32_t v = 0; v < n; v++) {
		for (int k = 0; k < 3; k++) {
			// The shaders' read: two words, shifted.
			const uint32_t word = at >> 5;
			const uint32_t shift = at & 31u;
			const uint64_t window = uint64_t(w[4 + word]) | (uint64_t(w[4 + word + 1]) << 32);
			const uint32_t value = bits[k] == 0 ? 0u : uint32_t((window >> shift) & ((uint64_t(1) << bits[k]) - 1));
			r_xyz[v * 3 + k] = float(int32_t(w[k]) + int32_t(value)) * step;
			at += bits[k];
		}
	}
	return true;
}
